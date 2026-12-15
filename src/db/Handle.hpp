#pragma once

#include "core/IdPool.hpp"
#include "core/Options.hpp"
#include "db/Connection.hpp"
#include "db/Query.hpp"
#include "db/Worker.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mysqlplus::db {

class Handle {
public:
    static std::shared_ptr<Handle> Create(
        std::uint32_t id,
        std::string host,
        std::string user,
        std::string password,
        std::string database,
        const ConnectionOptions& options,
        bool& out_worker_alloc_failed);

    ~Handle();

    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    std::uint32_t Id() const { return id_; }
    const std::string& Host() const { return host_; }
    const std::string& User() const { return user_; }
    const std::string& Database() const { return database_; }
    std::uint32_t EffectivePort() const {
        return options_.server_port == 0 ? 3306u : options_.server_port;
    }
    const ConnectionOptions& GetOptions() const { return options_; }

    // Synchronous main-connection operations (server thread only)
    QueryOutcome ExecuteSync(std::string_view sql, bool want_data, std::string* steal_sql = nullptr);
    bool EscapeString(std::string_view src, std::string& dest);
    bool BackslashEscapes() const;
    bool SetCharset(std::string_view charset);
    bool GetCharset(std::string& out_charset) const;
    bool GetStatus(std::string& out_status);
    void GetLastError(unsigned int& out_errno, std::string& out_error) const;
    void SetLastError(unsigned int err_no, std::string err_msg);

    // Asynchronous worker dispatch (tquery preserves total FIFO order; pquery round-robins pool)
    bool QueueTQuery(QueryTask task);
    bool QueuePQuery(QueryTask task);
    std::uint32_t UnprocessedQueries() const;

    // State of the tquery connection, read without network traffic.
    bool IsConnected() const;
    bool IsDown() const;
    // Returns true once for each change between "up" and "down" since the handle was created.
    bool PollStateChange(bool& out_connected);

    struct Statistics {
        std::uint32_t queries = 0;
        std::uint32_t errors = 0;
        std::uint32_t average_us = 0;
        std::uint32_t max_us = 0;
        std::uint32_t reconnects = 0;
        std::uint32_t wait_ms = 0;
    };
    Statistics GetStatistics() const;

    void Close();
    void ShutdownWithDeadline(
        std::chrono::steady_clock::time_point deadline,
        std::size_t& out_lost_count,
        std::vector<std::string>& out_lost_samples);

private:
    Handle(
        std::uint32_t id,
        std::string host,
        std::string user,
        std::string password,
        std::string database,
        const ConnectionOptions& options);

    bool ShouldAbortSyncOnWorkerState(unsigned int& out_errno, std::string& out_error);
    void NotifyWorkerIfMainDropped(bool main_attempted_network);

    std::uint32_t id_ = 0;
    std::string host_;
    std::string user_;
    std::string password_;
    std::string database_;
    ConnectionOptions options_;

    std::unique_ptr<Connection> main_conn_;
    std::unique_ptr<Worker> tquery_worker_;
    std::vector<std::unique_ptr<Worker>> pool_workers_;
    std::size_t pool_cursor_ = 0;
    std::atomic<std::uint64_t> last_worker_epoch_seen_{0};
    std::uint64_t sync_wait_us_ = 0;
    bool reported_connected_ = true;
    bool closed_ = false;
};

class HandleManager {
public:
    static HandleManager& Instance();

    std::uint32_t Connect(
        std::string host,
        std::string user,
        std::string password,
        std::string database,
        const ConnectionOptions& options,
        bool& out_reused_duplicate);

    std::shared_ptr<Handle> Get(std::uint32_t id) const;
    // Handles that went down (false) or came back (true) since the last call.
    void PollStateChanges(std::vector<std::pair<std::shared_ptr<Handle>, bool>>& out);
    bool Close(std::uint32_t id);
    void ShutdownAll();

private:
    HandleManager() = default;

    std::shared_ptr<Handle> FindDuplicate(
        std::string_view host,
        std::string_view user,
        std::string_view database,
        std::uint32_t port) const;

    IdPool pool_;
    std::unordered_map<std::uint32_t, std::shared_ptr<Handle>> handles_;
};

} // namespace mysqlplus::db
