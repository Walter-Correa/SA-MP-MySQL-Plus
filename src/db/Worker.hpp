#pragma once

#include "db/Connection.hpp"
#include "db/Query.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace mysqlplus::db {

class Worker {
public:
    static constexpr std::size_t kMaxQueueSize = 65536u;

    Worker(
        std::string host,
        std::string user,
        std::string password,
        std::string database,
        const ConnectionOptions& options);
    ~Worker();

    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    // Launches the worker thread. If connect_now is true, the worker connects immediately on startup;
    // otherwise it seeds the initial error from main without another connection attempt.
    bool StartAsync(
        bool connect_now,
        unsigned int seed_errno,
        std::string seed_error,
        std::string& out_thread_err);

    // Waits until initial connection attempt on startup completes.
    bool WaitStartup(std::chrono::steady_clock::time_point deadline);

    // Enqueues a query task. Returns false if stopping or queue limit reached.
    bool Enqueue(QueryTask task);

    void SetTargetCharset(std::string charset);

    std::uint32_t UnprocessedCount() const {
        return unprocessed_.load(std::memory_order_acquire);
    }

    bool IsConnected() const noexcept {
        return conn_ && conn_->IsConnectedAtomic();
    }
    bool IsTransportDisconnected() const noexcept {
        return conn_ && !conn_->IsConnectedAtomic() && conn_->IsTransportDisconnectedAtomic();
    }
    bool HadFailedConnect() const noexcept {
        return conn_ && conn_->HadFailedConnectAtomic();
    }
    bool LastConnectTimedOut() const noexcept {
        return conn_ && conn_->LastConnectTimedOutAtomic();
    }
    std::uint64_t ReconnectEpoch() const noexcept {
        return conn_ ? conn_->ReconnectEpoch() : 0u;
    }
    void GetLastError(unsigned int& out_errno, std::string& out_error) const {
        if (conn_) {
            conn_->GetLastError(out_errno, out_error);
        } else {
            out_errno = 0;
            out_error.clear();
        }
    }
    void RequestCheckConnection();
    bool IsCheckInProgress() const noexcept {
        return check_in_progress_.load(std::memory_order_acquire);
    }

    // Drains all queued tasks cleanly and joins thread.
    void RequestStop();
    void Join();
    void FlushAndStop();

    // Drains queued tasks until deadline; force-aborts socket if exceeded.
    void StopWithDeadline(
        std::chrono::steady_clock::time_point deadline,
        std::size_t& out_lost_count,
        std::vector<std::string>& out_lost_samples);

private:
    void ThreadMain(bool connect_now, unsigned int seed_errno, std::string seed_error);

    std::unique_ptr<Connection> conn_;

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable done_cv_;
    std::deque<QueryTask> queue_;
    bool stopping_ = false;
    bool busy_ = false;
    std::shared_ptr<const std::vector<std::string>> busy_statements_;
    std::size_t busy_stmt_index_ = 0;
    bool startup_done_ = false;
    bool startup_connected_ = false;
    bool exited_ = false;
    bool check_requested_ = false;
    std::atomic<bool> check_in_progress_{false};

    std::atomic<std::uint32_t> unprocessed_{0};
    std::thread thread_;
};

} // namespace mysqlplus::db
