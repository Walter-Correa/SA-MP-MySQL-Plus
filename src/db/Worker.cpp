#include "db/Worker.hpp"

#include "core/Logger.hpp"

#include <errmsg.h>
#include <exception>

namespace mysqlplus::db {

Worker::Worker(
    std::string host,
    std::string user,
    std::string password,
    std::string database,
    const ConnectionOptions& options)
    : conn_(std::make_unique<Connection>(
          std::move(host), std::move(user), std::move(password), std::move(database), options)) {
}

Worker::~Worker() {
    FlushAndStop();
}

bool Worker::StartAsync(
    bool connect_now,
    unsigned int seed_errno,
    std::string seed_error,
    std::string& out_thread_err) {

    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = false;
        busy_ = false;
        startup_done_ = false;
        startup_connected_ = false;
        exited_ = false;
        check_requested_ = false;
        check_in_progress_.store(false, std::memory_order_release);
    }

    try {
        thread_ = std::thread(
            &Worker::ThreadMain, this, connect_now, seed_errno, std::move(seed_error));
        return true;
    } catch (const std::exception& ex) {
        out_thread_err = ex.what();
        Logger::Instance().Log(
            LogLevel::Error,
            std::string("failed to create worker thread: ") + ex.what());
        return false;
    } catch (...) {
        out_thread_err = "unknown error creating worker thread";
        Logger::Instance().Log(LogLevel::Error, "failed to create worker thread: unknown error");
        return false;
    }
}

bool Worker::WaitStartup(std::chrono::steady_clock::time_point deadline) {
    std::unique_lock<std::mutex> lock(mutex_);
    cv_.wait_until(lock, deadline, [&] { return startup_done_ || exited_; });
    return startup_connected_;
}

bool Worker::Enqueue(QueryTask task) {
    bool was_empty = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || exited_) {
            return false;
        }
        if (queue_.size() >= kMaxQueueSize) {
            return false;
        }
        was_empty = queue_.empty();
        // Increment unprocessed counter by statement count (empty batch counts 1 until callback).
        const std::uint32_t weight = (task.batch_statements && !task.batch_statements->empty())
            ? static_cast<std::uint32_t>(task.batch_statements->size())
            : 1u;
        unprocessed_.fetch_add(weight, std::memory_order_release);
        try {
            queue_.push_back(std::move(task));
        } catch (...) {
            unprocessed_.fetch_sub(weight, std::memory_order_release);
            throw;
        }
    }
    if (was_empty) {
        cv_.notify_one();
    }
    return true;
}

void Worker::RequestCheckConnection() {
    check_in_progress_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || exited_) {
            check_in_progress_.store(false, std::memory_order_release);
            return;
        }
        check_requested_ = true;
    }
    cv_.notify_one();
}

void Worker::SetTargetCharset(std::string charset) {
    if (conn_) {
        conn_->SetTargetCharset(std::move(charset));
    }
}

void Worker::RequestStop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        if (queue_.empty() && !busy_ && conn_) {
            conn_->CancelBackgroundConnect();
        }
    }
    cv_.notify_one();
}

void Worker::Join() {
    if (thread_.joinable()) {
        thread_.join();
    }
}

void Worker::FlushAndStop() {
    if (!thread_.joinable()) {
        return;
    }
    std::size_t lost_count = 0;
    std::vector<std::string> lost_samples;
    StopWithDeadline(
        std::chrono::steady_clock::now() + std::chrono::seconds(10),
        lost_count,
        lost_samples);
}

void Worker::StopWithDeadline(
    std::chrono::steady_clock::time_point deadline,
    std::size_t& out_lost_count,
    std::vector<std::string>& out_lost_samples) {

    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        if (queue_.empty() && !busy_ && conn_) {
            conn_->CancelBackgroundConnect();
        }
    }
    cv_.notify_one();

    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (!exited_) {
            done_cv_.wait_until(lock, deadline, [&] { return exited_; });
        }
        if (!exited_) {
            for (const auto& q : queue_) {
                if (q.batch_statements && !q.batch_statements->empty()) {
                    out_lost_count += q.batch_statements->size();
                    for (const auto& stmt : *q.batch_statements) {
                        if (out_lost_samples.size() < 20u) {
                            out_lost_samples.push_back(stmt);
                        } else {
                            break;
                        }
                    }
                } else {
                    ++out_lost_count;
                    if (out_lost_samples.size() < 20u) {
                        out_lost_samples.push_back(q.sql);
                    }
                }
            }
            if (busy_) {
                if (busy_statements_ && busy_stmt_index_ < busy_statements_->size()) {
                    const std::size_t total = busy_statements_->size();
                    out_lost_count += (total - busy_stmt_index_);
                    for (std::size_t i = busy_stmt_index_; i < total && out_lost_samples.size() < 20u; ++i) {
                        out_lost_samples.push_back((*busy_statements_)[i]);
                    }
                } else {
                    ++out_lost_count;
                }
            }
            unprocessed_.store(0, std::memory_order_release);
            queue_.clear();
            if (conn_) {
                conn_->CancelWait();
            }
        }
    }

    if (thread_.joinable()) {
        thread_.join();
    }
}

void Worker::ThreadMain(bool connect_now, unsigned int seed_errno, std::string seed_error) {
    mysql_thread_init();
    try {
        bool connected = false;
        if (connect_now) {
            connected = conn_->ConnectInitial();
        } else {
            conn_->SeedInitialFailure(seed_errno, std::move(seed_error));
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            startup_done_ = true;
            startup_connected_ = connected;
        }
        cv_.notify_all();

        for (;;) {
            QueryTask task;
            bool do_verify = false;
            bool do_bg_reconnect = false;
            bool do_idle_check = false;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                for (;;) {
                    if (stopping_ && queue_.empty()) {
                        check_requested_ = false;
                        check_in_progress_.store(false, std::memory_order_release);
                        break;
                    }
                    if (check_requested_) {
                        check_requested_ = false;
                        do_verify = true;
                        break;
                    }
                    if (!queue_.empty()) {
                        task = std::move(queue_.front());
                        queue_.pop_front();
                        busy_ = true;
                        busy_statements_ = task.batch_statements;
                        busy_stmt_index_ = 0;
                        break;
                    }
                    if (conn_ && conn_->ShouldAutoReconnect() && !conn_->IsConnectedAtomic()) {
                        const auto next_at = conn_->NextRetryAt();
                        const auto now = std::chrono::steady_clock::now();
                        if (next_at.time_since_epoch().count() == 0 || now >= next_at) {
                            do_bg_reconnect = true;
                            break;
                        }
                        cv_.wait_until(lock, next_at, [&] {
                            return stopping_ || !queue_.empty() || check_requested_;
                        });
                        continue;
                    }
                    const auto has_work = [&] {
                        return stopping_ || !queue_.empty() || check_requested_;
                    };
                    if (!idle_check_) {
                        cv_.wait(lock, has_work);
                    } else if (!cv_.wait_for(lock, kIdleCheckInterval, has_work)) {
                        do_idle_check = true;
                        break;
                    }
                }
            }

            if (do_verify) {
                if (conn_) {
                    conn_->VerifyConnection();
                }
                check_in_progress_.store(false, std::memory_order_release);
                continue;
            }
            if (do_idle_check) {
                if (conn_ && conn_->IsIdleConnectionDropped()) {
                    conn_->VerifyConnection();
                }
                continue;
            }
            if (do_bg_reconnect) {
                if (conn_) {
                    conn_->TryBackgroundReconnect();
                }
                continue;
            }
            if (!busy_) {
                break;
            }

            const bool has_batch_stmts =
                (task.batch_statements && !task.batch_statements->empty());

            if (task.batch_runner) {
                struct Progress final : public WorkerProgress {
                    Worker* self = nullptr;
                    void AdvanceStatement() override {
                        std::lock_guard<std::mutex> lock(self->mutex_);
                        if (self->busy_statements_ &&
                            self->busy_stmt_index_ < self->busy_statements_->size()) {
                            ++self->busy_stmt_index_;
                            const std::uint32_t prev = self->unprocessed_.load(std::memory_order_acquire);
                            if (prev > 0u) {
                                self->unprocessed_.fetch_sub(1u, std::memory_order_release);
                            }
                        }
                    }
                } progress;
                progress.self = this;
                try {
                    task.batch_runner(*conn_, progress);
                } catch (const std::exception& ex) {
                    Logger::Instance().Log(
                        LogLevel::Error,
                        std::string("worker batch task exception: ") + ex.what());
                } catch (...) {
                    Logger::Instance().Log(LogLevel::Error, "worker batch task unknown exception");
                }
            } else {
                QueryOutcome outcome;
                try {
                    outcome = conn_->ExecuteQuery(task.sql, task.want_data, &task.sql);
                } catch (const std::exception& ex) {
                    outcome.ok = false;
                    outcome.err_no = CR_UNKNOWN_ERROR;
                    outcome.err_msg = std::string("worker execution exception: ") + ex.what();
                    outcome.sql = std::move(task.sql);
                } catch (...) {
                    outcome.ok = false;
                    outcome.err_no = CR_UNKNOWN_ERROR;
                    outcome.err_msg = "unknown worker execution exception";
                    outcome.sql = std::move(task.sql);
                }

                if (task.on_complete) {
                    try {
                        task.on_complete(std::move(outcome));
                    } catch (const std::exception& ex) {
                        Logger::Instance().Log(
                            LogLevel::Error,
                            std::string("worker completion handler exception: ") + ex.what());
                    } catch (...) {
                        Logger::Instance().Log(
                            LogLevel::Error,
                            "worker completion handler unknown exception");
                    }
                }
            }

            std::size_t unadvanced = 0;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (has_batch_stmts && busy_statements_ &&
                    busy_stmt_index_ < busy_statements_->size()) {
                    unadvanced = busy_statements_->size() - busy_stmt_index_;
                }
                busy_ = false;
                busy_statements_.reset();
                busy_stmt_index_ = 0;
            }
            if (!has_batch_stmts) {
                const std::uint32_t prev = unprocessed_.load(std::memory_order_acquire);
                if (prev > 0) {
                    unprocessed_.fetch_sub(1, std::memory_order_release);
                }
            } else if (unadvanced > 0) {
                const std::uint32_t prev = unprocessed_.load(std::memory_order_acquire);
                const std::uint32_t sub = static_cast<std::uint32_t>(
                    std::min<std::size_t>(prev, unadvanced));
                if (sub > 0) {
                    unprocessed_.fetch_sub(sub, std::memory_order_release);
                }
            }
        }
    } catch (const std::exception& ex) {
        Logger::Instance().Log(
            LogLevel::Error,
            std::string("worker thread error: ") + ex.what());
    } catch (...) {
        Logger::Instance().Log(LogLevel::Error, "worker thread terminated with unknown error");
    }

    if (conn_) {
        conn_->Close();
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        startup_done_ = true;
        busy_ = false;
        exited_ = true;
    }
    cv_.notify_all();
    done_cv_.notify_all();
    mysql_thread_end();
}

} // namespace mysqlplus::db
