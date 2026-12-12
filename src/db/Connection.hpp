#pragma once

#include "core/Options.hpp"
#include "db/Query.hpp"
#include "db/Result.hpp"

#include <mysql.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

namespace mysqlplus::db {

class Connection {
public:
    Connection(
        std::string host,
        std::string user,
        std::string password,
        std::string database,
        const ConnectionOptions& options);
    ~Connection();

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    // Attempts initial connection (10s connect timeout).
    bool ConnectInitial();

    // Copies initial failure info from main connection when skipping immediate worker connect.
    void SeedInitialFailure(unsigned int err_no, std::string err_msg);

    void Close();

    // Requests cancellation of in-flight socket wait operations (thread-safe, lock-free).
    void CancelWait() noexcept;
    void CancelBackgroundConnect() noexcept;
    bool IsCancelRequested() const noexcept {
        return closed_.load(std::memory_order_acquire) ||
               (background_connect_active_.load(std::memory_order_acquire) &&
                cancel_background_connect_.load(std::memory_order_acquire));
    }

    bool IsConnected() const;
    bool IsConnectedAndSocketHealthy();
    bool IsConnectedAtomic() const noexcept {
        return connected_atomic_.load(std::memory_order_acquire);
    }
    bool IsTransportDisconnectedAtomic() const noexcept {
        return transport_disconnected_atomic_.load(std::memory_order_acquire);
    }
    bool HasActiveBackoffAtomic() const noexcept {
        return has_active_backoff_atomic_.load(std::memory_order_acquire);
    }
    bool HadFailedConnectAtomic() const noexcept {
        return had_failed_connect_atomic_.load(std::memory_order_acquire);
    }
    bool LastConnectTimedOutAtomic() const noexcept {
        return last_connect_timed_out_atomic_.load(std::memory_order_acquire);
    }
    std::uint64_t ReconnectEpoch() const noexcept {
        return reconnect_epoch_.load(std::memory_order_acquire);
    }
    bool ShouldAutoReconnect() const noexcept {
        return options_.auto_reconnect;
    }

    bool TryBackgroundReconnect();
    bool VerifyConnection();
    std::chrono::steady_clock::time_point NextRetryAt() const noexcept;
    void ResetBackoffForWorkerRecovery();
    void SetLastError(unsigned int err_no, std::string err_msg);

    QueryOutcome ExecuteQuery(
        std::string_view sql,
        bool want_data,
        std::string* steal_sql = nullptr,
        bool worker_check_pending = false,
        bool* out_attempted_network = nullptr,
        bool back_to_back = false);

    bool EscapeString(std::string_view src, std::string& dest);
    bool SetCharset(std::string_view charset, bool& out_should_propagate);
    bool GetCharset(std::string& out_charset) const;
    bool GetStatus(
        std::string& out_status,
        bool worker_check_pending = false,
        bool* out_attempted_network = nullptr);
    void GetLastError(unsigned int& out_errno, std::string& out_error) const;

    static bool ApplyTcpKeepalive(std::uintptr_t socket_fd);

    // Schedules charset update on next query (safe for worker threads without blocking caller).
    void SetTargetCharset(std::string charset);

    unsigned int EffectivePort() const {
        return options_.server_port == 0 ? 3306u : options_.server_port;
    }

private:
    bool OpenPhysicalConnection(bool is_reconnect);
    bool EnsureReadyForQuery(bool worker_check_pending, bool* out_attempted_network, bool back_to_back = false);
    bool TryReconnectWithBackoff(bool worker_check_pending);
    bool ApplyCharsetOnConnectedMysql(MYSQL* conn, std::string_view charset_name);
    void ClosePhysicalLocked();
    void RecordDisconnectLocked(unsigned int err_no, std::string err_msg, bool advance_backoff);
    void RecordRetryBackoffLocked(unsigned int err_no, std::chrono::steady_clock::time_point now);
    void PublishLastError(unsigned int err_no, std::string err_msg);
    bool SyncPendingCharsetStateLocked();
    void ConsumePendingCharsetLocked();
    bool HasIoDeadlineExpiredLocked() const noexcept;
    static bool IsIdleSocketUnhealthy(my_socket sock);
    static bool IsTransportDisconnectError(unsigned int err_no);
    static bool IsPermanentConnectError(unsigned int err_no);
    static bool IsImmediateRetryError(unsigned int err_no, bool was_in_trans);
    static int IoWaitCallback(my_socket sock, my_bool is_read, int timeout_ms);

    static constexpr unsigned int kInitialConnectTimeoutSec = 10u;
    // A worker query that follows a successful one with no wait in between, and a statement of an SQL file
    // that follows a successful statement of that file, skip the idle-socket poll when the previous
    // one ended less than this long ago (see EnsureReadyForQuery).
    static constexpr std::chrono::milliseconds kBackToBackProbeSkip{10};
    static constexpr unsigned int kReconnectTimeoutSec = 5u;
    static constexpr unsigned int kPingTimeoutSec = 5u;
    static constexpr unsigned int kPermanentErrorBackoffSec = 30u;

    std::string host_;
    std::string user_;
    std::string password_;
    std::string database_;
    ConnectionOptions options_;

    mutable std::mutex mutex_;
    mutable std::mutex charset_mutex_;
    mutable std::mutex error_mutex_;
    MYSQL* mysql_ = nullptr;
    bool connected_ = false;
    std::atomic<bool> closed_{false};
    std::atomic<bool> connected_atomic_{false};
    std::atomic<bool> transport_disconnected_atomic_{false};
    std::atomic<bool> has_active_backoff_atomic_{false};
    std::atomic<bool> had_failed_connect_atomic_{false};
    std::atomic<bool> last_connect_timed_out_atomic_{false};
    std::atomic<std::uint64_t> reconnect_epoch_{0};
    std::atomic<bool> background_connect_active_{false};
    std::atomic<bool> cancel_background_connect_{false};
    std::atomic<std::int64_t> next_retry_at_ns_{0};

#ifdef _WIN32
    static constexpr my_socket kInvalidSocket = static_cast<my_socket>(~static_cast<my_socket>(0));
#else
    static constexpr my_socket kInvalidSocket = -1;
#endif

    std::string requested_charset_;
    std::string pending_worker_charset_;
    bool has_pending_charset_ = false;
    std::string escape_charset_{"latin1"};
    bool escape_no_backslash_ = false;
    unsigned int server_status_ = 0;

    unsigned int last_errno_ = 0;
    std::string last_error_;

    bool outage_error_logged_ = false;
#ifdef _WIN32
    bool ssl_cipher_warned_ = false;
#endif
    std::chrono::steady_clock::time_point disconnect_started_at_{};
    std::size_t backoff_step_ = 0;
    std::chrono::steady_clock::time_point next_retry_at_{};
    std::chrono::steady_clock::time_point last_retry_during_check_at_{};
    // End of the last successful query on this connection; cleared when a query starts and on disconnect.
    std::chrono::steady_clock::time_point last_io_ok_at_{};
    std::chrono::steady_clock::time_point io_deadline_{};
    bool io_timed_out_ = false;
    my_socket keepalive_applied_sock_ = kInvalidSocket;
};

} // namespace mysqlplus::db
