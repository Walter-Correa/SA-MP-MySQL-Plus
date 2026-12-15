#include "db/Handle.hpp"

#include "core/Logger.hpp"

#include <errmsg.h>
#include <algorithm>
#include <chrono>

namespace mysqlplus::db {

Handle::Handle(
    std::uint32_t id,
    std::string host,
    std::string user,
    std::string password,
    std::string database,
    const ConnectionOptions& options)
    : id_(id)
    , host_(std::move(host))
    , user_(std::move(user))
    , password_(std::move(password))
    , database_(std::move(database))
    , options_(options)
    , main_conn_(std::make_unique<Connection>(host_, user_, password_, database_, options_)) {
    main_conn_->ApplySyncQueryTimeout();
    main_conn_->SetLabel("handle " + std::to_string(id_) + ", mysql_query");
}

Handle::~Handle() {
    Close();
}

std::shared_ptr<Handle> Handle::Create(
    std::uint32_t id,
    std::string host,
    std::string user,
    std::string password,
    std::string database,
    const ConnectionOptions& options,
    bool& out_worker_alloc_failed) {

    out_worker_alloc_failed = false;
    auto handle = std::shared_ptr<Handle>(
        new Handle(id, host, user, password, database, options));

    const bool main_ok = handle->main_conn_->ConnectInitial();
    unsigned int seed_errno = 0;
    std::string seed_error;
    if (!main_ok) {
        handle->main_conn_->GetLastError(seed_errno, seed_error);
    }

    handle->tquery_worker_ = std::make_unique<Worker>(host, user, password, database, options);
    const std::uint32_t pool_count = options.pool_size;
    handle->pool_workers_.reserve(pool_count);
    for (std::uint32_t i = 0; i < pool_count; ++i) {
        handle->pool_workers_.push_back(
            std::make_unique<Worker>(host, user, password, database, options));
    }

    handle->tquery_worker_->SetConnectionLabel("handle " + std::to_string(id) + ", mysql_tquery");
    for (std::uint32_t i = 0; i < pool_count; ++i) {
        handle->pool_workers_[i]->SetConnectionLabel(
            "handle " + std::to_string(id) + ", mysql_pquery " + std::to_string(i + 1) + "/" + std::to_string(pool_count));
    }
    handle->tquery_worker_->EnableIdleCheck();
    std::string thread_err;
    if (!handle->tquery_worker_->StartAsync(main_ok, seed_errno, seed_error, thread_err)) {
        out_worker_alloc_failed = true;
        handle->Close();
        return nullptr;
    }

    for (auto& pw : handle->pool_workers_) {
        if (!pw->StartAsync(main_ok, seed_errno, seed_error, thread_err)) {
            out_worker_alloc_failed = true;
            handle->Close();
            return nullptr;
        }
    }

    if (main_ok) {
        const auto startup_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(11);
        handle->tquery_worker_->WaitStartup(startup_deadline);
        for (auto& pw : handle->pool_workers_) {
            pw->WaitStartup(startup_deadline);
        }
    }
    handle->last_worker_epoch_seen_.store(
        handle->tquery_worker_->ReconnectEpoch(), std::memory_order_release);
    handle->reported_connected_ = main_ok;

    return handle;
}

bool Handle::ShouldAbortSyncOnWorkerState(unsigned int& out_errno, std::string& out_error) {
    if (!options_.auto_reconnect || !tquery_worker_) {
        return false;
    }
    const std::uint64_t worker_epoch = tquery_worker_->ReconnectEpoch();
    const std::uint64_t prev_epoch = last_worker_epoch_seen_.load(std::memory_order_acquire);
    if (worker_epoch != prev_epoch) {
        last_worker_epoch_seen_.store(worker_epoch, std::memory_order_release);
        main_conn_->ResetBackoffForWorkerRecovery();
    }

    // Rule 1: Worker has not had any failed connect attempt since last connected -> proceed normally.
    if (!tquery_worker_->HadFailedConnect()) {
        return false;
    }
    // Rule 4: Non-transport error (e.g., 1040, 1045) -> main decides on its own backoff.
    if (!tquery_worker_->IsTransportDisconnected()) {
        return false;
    }

    // Rules 2 & 3: Worker had a failed transport connect attempt.
    const bool main_healthy = main_conn_->IsConnectedAndSocketHealthy();
    if (main_healthy && !tquery_worker_->LastConnectTimedOut()) {
        return false;
    }

    tquery_worker_->GetLastError(out_errno, out_error);
    if (out_errno == 0) {
        out_errno = CR_SERVER_GONE_ERROR;
    }
    if (out_error.empty()) {
        out_error = "MySQL server has gone away";
    }
    main_conn_->SetLastError(out_errno, out_error);
    return true;
}

void Handle::NotifyWorkerIfMainDropped(bool main_attempted_network) {
    if (!main_attempted_network || !options_.auto_reconnect || !tquery_worker_) {
        return;
    }
    if (!main_conn_->IsConnectedAtomic() &&
        main_conn_->IsTransportDisconnectedAtomic() &&
        main_conn_->HasActiveBackoffAtomic() &&
        tquery_worker_->IsConnected() &&
        !tquery_worker_->IsCheckInProgress()) {
        tquery_worker_->RequestCheckConnection();
    }
}

QueryOutcome Handle::ExecuteSync(std::string_view sql, bool want_data, std::string* movable_sql) {
    QueryOutcome aborted;
    if (ShouldAbortSyncOnWorkerState(aborted.err_no, aborted.err_msg)) {
        aborted.ok = false;
        aborted.not_sent = true;
        if (movable_sql && !movable_sql->empty()) {
            aborted.sql = std::move(*movable_sql);
        } else {
            aborted.sql.assign(sql);
        }
        main_conn_->NoteRefusedQuery(aborted);
        return aborted;
    }
    const bool check_pending = tquery_worker_ && tquery_worker_->IsCheckInProgress();
    bool attempted_network = false;
    const auto started = std::chrono::steady_clock::now();
    QueryOutcome out = main_conn_->ExecuteQuery(sql, want_data, movable_sql, check_pending, &attempted_network);
    sync_wait_us_ += static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started).count());
    if (!out.ok) {
        NotifyWorkerIfMainDropped(attempted_network);
    }
    return out;
}

bool Handle::EscapeString(std::string_view src, std::string& dest) {
    return main_conn_->EscapeString(src, dest);
}

bool Handle::BackslashEscapes() const {
    return main_conn_->BackslashEscapes();
}

bool Handle::SetCharset(std::string_view charset) {
    bool should_propagate = false;
    const bool ok = main_conn_->SetCharset(charset, should_propagate);
    if (should_propagate) {
        std::string cs(charset);
        if (tquery_worker_) {
            tquery_worker_->SetTargetCharset(cs);
        }
        for (auto& pw : pool_workers_) {
            pw->SetTargetCharset(cs);
        }
    }
    return ok;
}

bool Handle::GetCharset(std::string& out_charset) const {
    return main_conn_->GetCharset(out_charset);
}

bool Handle::GetStatus(std::string& out_status) {
    unsigned int err_no = 0;
    std::string err_msg;
    if (ShouldAbortSyncOnWorkerState(err_no, err_msg)) {
        return false;
    }
    const bool check_pending = tquery_worker_ && tquery_worker_->IsCheckInProgress();
    bool attempted_network = false;
    const bool ok = main_conn_->GetStatus(out_status, check_pending, &attempted_network);
    if (!ok) {
        NotifyWorkerIfMainDropped(attempted_network);
    }
    return ok;
}

void Handle::GetLastError(unsigned int& out_errno, std::string& out_error) const {
    main_conn_->GetLastError(out_errno, out_error);
}

void Handle::SetLastError(unsigned int err_no, std::string err_msg) {
    main_conn_->SetLastError(err_no, std::move(err_msg));
}

bool Handle::QueueTQuery(QueryTask task) {
    if (closed_ || !tquery_worker_) {
        return false;
    }
    return tquery_worker_->Enqueue(std::move(task));
}

bool Handle::QueuePQuery(QueryTask task) {
    if (closed_) {
        return false;
    }
    if (pool_workers_.empty()) {
        return QueueTQuery(std::move(task));
    }
    const std::size_t n = pool_workers_.size();
    const std::size_t start = pool_cursor_ % n;
    std::size_t best_connected_idx = n;
    std::uint32_t best_connected_count = 0;
    std::size_t best_any_idx = start;
    std::uint32_t best_any_count = pool_workers_[start]->UnprocessedCount();

    for (std::size_t offset = 0; offset < n; ++offset) {
        const std::size_t idx = (start + offset) % n;
        const auto& pw = pool_workers_[idx];
        const std::uint32_t c = pw->UnprocessedCount();
        if (c < best_any_count) {
            best_any_count = c;
            best_any_idx = idx;
        }
        if (pw->IsConnected() &&
            (best_connected_idx == n || c < best_connected_count)) {
            best_connected_idx = idx;
            best_connected_count = c;
            if (c == 0) {
                break;
            }
        }
    }

    const std::size_t best_idx = (best_connected_idx != n) ? best_connected_idx : best_any_idx;
    pool_cursor_ = (best_idx + 1u) % n;
    return pool_workers_[best_idx]->Enqueue(std::move(task));
}

std::uint32_t Handle::UnprocessedQueries() const {
    std::uint32_t total = tquery_worker_ ? tquery_worker_->UnprocessedCount() : 0;
    for (const auto& pw : pool_workers_) {
        total += pw->UnprocessedCount();
    }
    return total;
}

bool Handle::IsConnected() const {
    return !closed_ && tquery_worker_ && tquery_worker_->IsConnected();
}

bool Handle::IsDown() const {
    return closed_ || !tquery_worker_ || tquery_worker_->IsDown();
}

bool Handle::PollStateChange(bool& out_connected) {
    if (closed_) {
        return false;
    }
    // Between the two states there is a short "reconnecting" one, which is not reported.
    if (reported_connected_ ? !IsDown() : !IsConnected()) {
        return false;
    }
    reported_connected_ = !reported_connected_;
    out_connected = reported_connected_;
    return true;
}

Handle::Statistics Handle::GetStatistics() const {
    Statistics out;
    std::uint64_t total_us = 0;
    std::uint64_t timed = 0;
    const auto add = [&](const ConnectionStats& s, std::uint64_t epoch) {
        const std::uint32_t queries = s.queries.load(std::memory_order_relaxed);
        out.queries += queries;
        out.errors += s.errors.load(std::memory_order_relaxed);
        out.max_us = std::max(out.max_us, s.max_us.load(std::memory_order_relaxed));
        out.reconnects += epoch > 1u ? static_cast<std::uint32_t>(epoch - 1u) : 0u;
        total_us += s.total_us.load(std::memory_order_relaxed);
        timed += queries;
    };
    if (main_conn_) {
        add(main_conn_->Stats(), main_conn_->ReconnectEpoch());
    }
    if (tquery_worker_ && tquery_worker_->Stats()) {
        add(*tquery_worker_->Stats(), tquery_worker_->ReconnectEpoch());
    }
    for (const auto& pw : pool_workers_) {
        if (pw->Stats()) {
            add(*pw->Stats(), pw->ReconnectEpoch());
        }
    }
    out.average_us = timed ? static_cast<std::uint32_t>(total_us / timed) : 0u;
    out.wait_ms = static_cast<std::uint32_t>(sync_wait_us_ / 1000u);
    return out;
}

void Handle::Close() {
    if (closed_) {
        return;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    std::size_t lost_count = 0;
    std::vector<std::string> lost_samples;
    ShutdownWithDeadline(deadline, lost_count, lost_samples);
    if (lost_count > 0) {
        Logger::Instance().Log(
            LogLevel::Error,
            "forced close after 10s timeout aborted " + std::to_string(lost_count) + " pending queries");
        for (std::size_t i = 0; i < lost_samples.size(); ++i) {
            Logger::Instance().Log(
                LogLevel::Error,
                "aborted query #" + std::to_string(i + 1) + ": \"" + lost_samples[i] + "\"");
        }
    }
}

void Handle::ShutdownWithDeadline(
    std::chrono::steady_clock::time_point deadline,
    std::size_t& out_lost_count,
    std::vector<std::string>& out_lost_samples) {

    if (closed_) {
        return;
    }
    closed_ = true;

    if (tquery_worker_) {
        tquery_worker_->StopWithDeadline(deadline, out_lost_count, out_lost_samples);
    }
    for (auto& pw : pool_workers_) {
        pw->StopWithDeadline(deadline, out_lost_count, out_lost_samples);
    }
    if (main_conn_) {
        main_conn_->Close();
    }
}

HandleManager& HandleManager::Instance() {
    static HandleManager instance;
    return instance;
}

std::shared_ptr<Handle> HandleManager::FindDuplicate(
    std::string_view host,
    std::string_view user,
    std::string_view database,
    std::uint32_t port) const {

    for (const auto& kv : handles_) {
        const auto& h = kv.second;
        if (h && h->Host() == host && h->User() == user &&
            h->Database() == database && h->EffectivePort() == port) {
            return h;
        }
    }
    return nullptr;
}

std::uint32_t HandleManager::Connect(
    std::string host,
    std::string user,
    std::string password,
    std::string database,
    const ConnectionOptions& options,
    bool& out_reused_duplicate) {

    out_reused_duplicate = false;
    const std::uint32_t eff_port = options.server_port == 0 ? 3306u : options.server_port;

    if (!Options::Instance().GetGlobal(GlobalOption::DuplicateConnections)) {
        if (auto dup = FindDuplicate(host, user, database, eff_port)) {
            out_reused_duplicate = true;
            if (Options::Instance().GetGlobal(GlobalOption::DuplicateConnectionWarning)) {
                Logger::Instance().Log(
                    LogLevel::Warning,
                    "duplicate connection detected: handle id " + std::to_string(dup->Id()) +
                        " already exists with host = '" + host + "', username = '" + user +
                        "' and database = '" + database + "'; mysql_connect returned that handle instead of "
                        "opening another connection, so mysql_close on it closes it for every script that uses it "
                        "(DUPLICATE_CONNECTIONS opens a new one, DUPLICATE_CONNECTION_WARNING hides this line)");
            }
            return dup->Id();
        }
    }

    const std::uint32_t id = pool_.Acquire();
    struct IdReleaseGuard {
        IdPool& pool;
        std::uint32_t acquired_id;
        bool active = true;
        ~IdReleaseGuard() {
            if (active && acquired_id != 0) {
                pool.Release(acquired_id);
            }
        }
    } release_guard{pool_, id, true};

    bool worker_alloc_failed = false;
    auto handle = Handle::Create(
        id,
        std::move(host),
        std::move(user),
        std::move(password),
        std::move(database),
        options,
        worker_alloc_failed);

    if (!handle || worker_alloc_failed) {
        return 0;
    }

    handles_.emplace(id, std::move(handle));
    release_guard.active = false;
    return id;
}

std::shared_ptr<Handle> HandleManager::Get(std::uint32_t id) const {
    if (id == 0) {
        return nullptr;
    }
    auto it = handles_.find(id);
    return (it != handles_.end()) ? it->second : nullptr;
}

void HandleManager::PollStateChanges(std::vector<std::pair<std::shared_ptr<Handle>, bool>>& out) {
    for (const auto& kv : handles_) {
        bool connected = false;
        if (kv.second->PollStateChange(connected)) {
            out.emplace_back(kv.second, connected);
        }
    }
}

bool HandleManager::Close(std::uint32_t id) {
    if (id == 0) {
        return false;
    }
    auto it = handles_.find(id);
    if (it == handles_.end()) {
        return false;
    }
    std::shared_ptr<Handle> h = std::move(it->second);
    handles_.erase(it);
    h->Close();
    pool_.Release(id);
    return true;
}

void HandleManager::ShutdownAll() {
    if (handles_.empty()) {
        pool_.Reset();
        return;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    std::size_t lost_count = 0;
    std::vector<std::string> lost_samples;

    // Move out map so handles cannot re-enter ShutdownAll.
    auto remaining = std::move(handles_);
    handles_.clear();

    for (auto& kv : remaining) {
        if (kv.second) {
            kv.second->ShutdownWithDeadline(deadline, lost_count, lost_samples);
        }
    }
    remaining.clear();
    pool_.Reset();

    if (lost_count > 0) {
        Logger::Instance().Log(
            LogLevel::Error,
            "forced shutdown after 10s timeout aborted " + std::to_string(lost_count) + " pending queries");
        for (std::size_t i = 0; i < lost_samples.size(); ++i) {
            Logger::Instance().Log(
                LogLevel::Error,
                "aborted query #" + std::to_string(i + 1) + ": \"" + lost_samples[i] + "\"");
        }
    }
}

} // namespace mysqlplus::db
