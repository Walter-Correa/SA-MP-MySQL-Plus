#include "db/Connection.hpp"

#include "core/Logger.hpp"
#include "core/SqlTemplate.hpp"
#include "db/WindowsTlsCiphers.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <system_error>

#ifdef _WIN32
#include <winsock2.h>
#include <mstcpip.h>
#else
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <errmsg.h>
#include <ma_global.h>
#ifndef HAVE_TLS
#define MYSQLPLUS_TEMP_HAVE_TLS 1
#define HAVE_TLS 1
#endif
#include <ma_pvio.h>
#ifdef MYSQLPLUS_TEMP_HAVE_TLS
#undef HAVE_TLS
#undef MYSQLPLUS_TEMP_HAVE_TLS
#endif
#undef min
#undef max
#undef swap
#undef test

namespace mysqlplus::db {

namespace {

constexpr std::array<int, 4> kBackoffSeconds = {1, 2, 4, 5};

bool AsciiIEquals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) {
            return false;
        }
    }
    return true;
}

bool IsUtf8Alias(std::string_view cs) noexcept {
    return AsciiIEquals(cs, "utf8") || AsciiIEquals(cs, "utf8mb3");
}

std::string NormalizePublicCharsetName(std::string_view cs) {
    if (IsUtf8Alias(cs)) {
        return "utf8";
    }
    return std::string(cs);
}

const MARIADB_CHARSET_INFO* FindConnectorCharset(std::string_view cs) {
    if (cs.empty()) {
        return nullptr;
    }
    if (IsUtf8Alias(cs)) {
        const MARIADB_CHARSET_INFO* info = mariadb_get_charset_by_name("utf8mb3");
        return info ? info : mariadb_get_charset_by_name("utf8");
    }
    std::string tmp(cs);
    return mariadb_get_charset_by_name(tmp.c_str());
}

std::string FormatDowntime(std::chrono::milliseconds ms) {
    const long long raw_ms = ms.count();
    if (raw_ms < 1000) {
        return std::to_string(raw_ms < 0 ? 0LL : raw_ms) + " ms";
    }
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.1f s", static_cast<double>(raw_ms) / 1000.0);
    return std::string(buf);
}

#ifdef _WIN32
bool QueryServerVar(MYSQL* conn, const char* sql, std::string& out_val) {
    out_val.clear();
    if (!conn || !sql) {
        return false;
    }
    if (mysql_real_query(conn, sql, static_cast<unsigned long>(std::strlen(sql))) != 0) {
        return false;
    }
    MYSQL_RES* res = mysql_store_result(conn);
    if (!res) {
        return false;
    }
    bool ok = false;
    if (MYSQL_ROW row = mysql_fetch_row(res)) {
        if (row[0] && row[0][0] != '\0') {
            out_val = row[0];
            ok = true;
        }
    }
    mysql_free_result(res);
    return ok;
}

void ConfigureDefaultWinCharset(
    MYSQL* conn,
    const std::function<bool(std::string_view)>& apply_charset,
    std::string& escape_charset) {

    auto active_fallback = [&]() {
        const char* active_cs = mysql_character_set_name(conn);
        if (active_cs && active_cs[0] != '\0') {
            escape_charset = NormalizePublicCharsetName(active_cs);
        }
    };

    std::string server_cs;
    if (!QueryServerVar(conn, "SELECT @@character_set_server", server_cs)) {
        const char* msg = mysql_error(conn);
        Logger::Instance().Log(
            LogLevel::Warning,
            "failed to query @@character_set_server on Windows connect: #" +
                std::to_string(mysql_errno(conn)) + " '" + (msg ? msg : "unknown error") + "'");
        active_fallback();
        return;
    }

    if (apply_charset(server_cs)) {
        static constexpr const char kSetCollation[] = "SET collation_connection = @@collation_server";
        if (mysql_real_query(conn, kSetCollation, static_cast<unsigned long>(sizeof(kSetCollation) - 1)) != 0) {
            const char* msg = mysql_error(conn);
            Logger::Instance().Log(
                LogLevel::Warning,
                "failed to sync collation_connection with @@collation_server: #" +
                    std::to_string(mysql_errno(conn)) + " '" + (msg ? msg : "unknown error") + "'");
        }
        return;
    }

    const char* err1 = mysql_error(conn);
    Logger::Instance().Log(
        LogLevel::Warning,
        "failed to set server character set '" + server_cs + "': #" +
            std::to_string(mysql_errno(conn)) + " '" + (err1 ? err1 : "unknown error") +
            "'; falling back to 'utf8mb4'");

    if (!apply_charset("utf8mb4")) {
        const char* err2 = mysql_error(conn);
        Logger::Instance().Log(
            LogLevel::Warning,
            "failed to apply fallback character set 'utf8mb4': #" +
                std::to_string(mysql_errno(conn)) + " '" + (err2 ? err2 : "unknown error") + "'");
        active_fallback();
    }
}
#else
std::string FindLinuxLocalSocket() {
    static constexpr const char* kSocketPaths[] = {
        "/run/mysqld/mysqld.sock",
        "/var/run/mysqld/mysqld.sock",
        "/var/lib/mysql/mysql.sock",
        "/tmp/mysql.sock"
    };
    for (const char* path : kSocketPaths) {
        struct stat st{};
        if (::stat(path, &st) == 0 && S_ISSOCK(st.st_mode)) {
            return path;
        }
    }
    return {};
}
#endif

bool ValidateSslFileExists(const std::string& path, std::string& out_err) {
    if (path.empty()) {
        return true;
    }
    std::error_code ec;
    const bool exists = std::filesystem::is_regular_file(std::filesystem::path(path), ec);
    if (!exists || ec) {
        out_err = "SSL file does not exist: '" + path + "'";
        return false;
    }
    return true;
}

thread_local Connection* g_active_io_connection = nullptr;

struct ScopedIoConnection {
    Connection* prev = nullptr;
    explicit ScopedIoConnection(Connection* conn) noexcept : prev(g_active_io_connection) {
        g_active_io_connection = conn;
    }
    ~ScopedIoConnection() {
        g_active_io_connection = prev;
    }
    ScopedIoConnection(const ScopedIoConnection&) = delete;
    ScopedIoConnection& operator=(const ScopedIoConnection&) = delete;
};

int AcceptTlsWithoutCaVerification(MARIADB_TLS* ctls, unsigned int /*flags*/) noexcept {
    // Mirrors MariaDB's ma_pvio_tls_verify_server_cert skip path so TLS remains mandatory
    // without peer CA verification when ssl_enable=1 and neither CA file nor CA path is set.
    if (ctls && ctls->pvio && ctls->pvio->mysql) {
        ctls->pvio->mysql->net.tls_verify_status = 0;
    }
    return 0;
}

} // namespace

// Limits the network waits of this connection while it lives; a zero limit waits as long as the connection lasts.
struct Connection::ScopedIoDeadline {
    Connection* conn;
    ScopedIoDeadline(Connection* c, std::chrono::milliseconds limit) noexcept : conn(c) {
        conn->io_timed_out_ = false;
        conn->io_deadline_ = limit.count() > 0 ? std::chrono::steady_clock::now() + limit
                                               : std::chrono::steady_clock::time_point{};
    }
    ~ScopedIoDeadline() {
        conn->io_deadline_ = {};
        conn->io_timed_out_ = false;
    }
    ScopedIoDeadline(const ScopedIoDeadline&) = delete;
    ScopedIoDeadline& operator=(const ScopedIoDeadline&) = delete;
};

Connection::Connection(
    std::string host,
    std::string user,
    std::string password,
    std::string database,
    const ConnectionOptions& options)
    : host_(std::move(host))
    , user_(std::move(user))
    , password_(std::move(password))
    , database_(std::move(database))
    , options_(options) {
}

Connection::~Connection() {
    Close();
}

void Connection::Close() {
    closed_.store(true, std::memory_order_release);
    std::lock_guard<std::mutex> lock(mutex_);
    ClosePhysicalLocked();
}

void Connection::CancelWait() noexcept {
    closed_.store(true, std::memory_order_release);
}

void Connection::CancelBackgroundConnect() noexcept {
    cancel_background_connect_.store(true, std::memory_order_release);
}

bool Connection::IsConnected() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return connected_ && mysql_ != nullptr;
}

bool Connection::IsConnectedAndSocketHealthy() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connected_ || !mysql_) {
        return false;
    }
    const my_socket sock = mysql_get_socket(mysql_);
    return !IsIdleSocketUnhealthy(sock);
}

void Connection::PublishLastError(unsigned int err_no, std::string err_msg) {
    std::lock_guard<std::mutex> lock(error_mutex_);
    last_errno_ = err_no;
    last_error_ = std::move(err_msg);
}

void Connection::SeedInitialFailure(unsigned int err_no, std::string err_msg) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto now = std::chrono::steady_clock::now();
    connected_ = false;
    connected_atomic_.store(false, std::memory_order_release);
    transport_disconnected_atomic_.store(IsTransportDisconnectError(err_no), std::memory_order_release);
    had_failed_connect_atomic_.store(true, std::memory_order_release);
    last_connect_timed_out_atomic_.store(false, std::memory_order_release);
    has_active_backoff_atomic_.store(true, std::memory_order_release);
    PublishLastError(err_no, std::move(err_msg));
    outage_error_logged_ = true;
    disconnect_started_at_ = now;
    backoff_step_ = 0;
    RecordRetryBackoffLocked(err_no, now);
}

bool Connection::ConnectInitial() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (closed_.load(std::memory_order_acquire)) {
        return false;
    }
    ScopedIoConnection io_scope(this);
    return OpenPhysicalConnection(false);
}

bool Connection::TryBackgroundReconnect() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (closed_.load(std::memory_order_acquire) || !options_.auto_reconnect || connected_) {
        return connected_;
    }
    const auto now = std::chrono::steady_clock::now();
    if (next_retry_at_.time_since_epoch().count() != 0 && now < next_retry_at_) {
        return false;
    }
    struct BgScope {
        std::atomic<bool>& flag;
        explicit BgScope(std::atomic<bool>& f) noexcept : flag(f) {
            flag.store(true, std::memory_order_release);
        }
        ~BgScope() {
            flag.store(false, std::memory_order_release);
        }
    } bg_scope(background_connect_active_);
    ScopedIoConnection io_scope(this);
    return OpenPhysicalConnection(true);
}

bool Connection::VerifyConnection() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (closed_.load(std::memory_order_acquire)) {
        return false;
    }
    struct BgScope {
        std::atomic<bool>& flag;
        explicit BgScope(std::atomic<bool>& f) noexcept : flag(f) {
            flag.store(true, std::memory_order_release);
        }
        ~BgScope() {
            flag.store(false, std::memory_order_release);
        }
    } bg_scope(background_connect_active_);
    ScopedIoConnection io_scope(this);
    if (!connected_ || !mysql_) {
        if (!options_.auto_reconnect) {
            return false;
        }
        return OpenPhysicalConnection(true);
    }

    io_timed_out_ = false;
    io_deadline_ = std::chrono::steady_clock::now() + std::chrono::seconds(kPingTimeoutSec);
    const int ping_rc = mysql_ping(mysql_);
    const bool timed_out = io_timed_out_ || HasIoDeadlineExpiredLocked();
    io_deadline_ = {};
    io_timed_out_ = false;

    if (ping_rc == 0 && !timed_out) {
        server_status_ = mysql_->server_status;
        escape_no_backslash_ = (server_status_ & SERVER_STATUS_NO_BACKSLASH_ESCAPES) != 0;
        return true;
    }

    const unsigned int err_no = mysql_errno(mysql_) ? mysql_errno(mysql_) : CR_SERVER_LOST;
    const char* err_raw = mysql_error(mysql_);
    std::string err_msg = (err_raw && err_raw[0] != '\0') ? err_raw : "MySQL server has gone away";
    last_connect_timed_out_atomic_.store(timed_out, std::memory_order_release);
    if (timed_out) {
        had_failed_connect_atomic_.store(true, std::memory_order_release);
    }
    trans_lost_ = (server_status_ & SERVER_STATUS_IN_TRANS) != 0;
    RecordDisconnectLocked(err_no, std::move(err_msg), timed_out);
    if (!options_.auto_reconnect || timed_out) {
        return false;
    }
    return OpenPhysicalConnection(true);
}

bool Connection::IsIdleConnectionDropped() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (closed_.load(std::memory_order_acquire) || !connected_ || !mysql_) {
        return false;
    }
    return IsIdleSocketUnhealthy(mysql_get_socket(mysql_));
}

void Connection::DropConnection() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (connected_) {
        RecordDisconnectLocked(CR_SERVER_LOST, "connection closed by the plugin", false);
    }
}

bool Connection::InTransaction() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return InTransactionLocked();
}

bool Connection::InTransactionLocked() const noexcept {
    return connected_ && (server_status_ & SERVER_STATUS_IN_TRANS) != 0;
}

std::uint32_t Connection::QueryTimeoutMs() const noexcept {
    return sync_query_timeout_ ? Options::Instance().SyncQueryTimeoutMs() : 0u;
}

std::chrono::milliseconds Connection::PrepareLimit(std::chrono::milliseconds usual) const noexcept {
    const std::uint32_t timeout_ms = QueryTimeoutMs();
    if (timeout_ms == 0) {
        return usual;
    }
    return std::clamp(std::chrono::milliseconds(timeout_ms), std::chrono::milliseconds(1000), usual);
}

std::string Connection::TimeoutMessage(std::uint32_t timeout_ms) {
    return "no answer from the database in " + std::to_string(timeout_ms) +
           " ms (SYNC_QUERY_TIMEOUT_MS); the connection was closed, but the database may still finish the query";
}

bool Connection::CloseAfterTimeoutLocked(std::uint32_t timeout_ms) {
    if (!io_timed_out_) {
        return false;
    }
    RecordDisconnectLocked(CR_SERVER_LOST, TimeoutMessage(timeout_ms), false);
    drop_reported_ = true;
    return true;
}

void Connection::FollowTransactionLocked(QueryOutcome& outcome, std::string_view sql, bool in_trans_before) {
    // The text of the query may have been moved to the outcome or to its result.
    if (!outcome.sql.empty()) {
        sql = outcome.sql;
    } else if (outcome.result && !outcome.result->ExecutedQuery().empty()) {
        sql = outcome.result->ExecutedQuery();
    }
    if (!outcome.ok && IsTransportDisconnectError(outcome.err_no)) {
        drop_reported_ = true;
    } else if (outcome.ok && !session_state_used_ && ChangesSessionState(sql)) {
        session_state_used_ = true;
    }
    TransactionWatch::Event e;
    e.sql = sql;
    e.ok = outcome.ok;
    e.in_trans_before = in_trans_before;
    e.in_trans_after = InTransactionLocked();
    e.err_no = outcome.err_no;
    e.err_msg = outcome.err_msg;
    try {
        outcome.warning = transaction_watch_.OnQuery(e);
    } catch (const std::bad_alloc&) {
        transaction_watch_.Reset(); // only the log depends on it
    }
}

void Connection::NoteRefusedQuery(QueryOutcome& refused) {
    stats_.errors.fetch_add(1u, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(mutex_);
    if (IsTransportDisconnectError(refused.err_no)) {
        drop_reported_ = true;
    }
    const bool in_trans = InTransactionLocked();
    refused.warning =
        transaction_watch_.OnQuery({refused.sql, false, in_trans, in_trans, refused.err_no, refused.err_msg});
}

void Connection::ForgetTransaction() {
    std::lock_guard<std::mutex> lock(mutex_);
    transaction_watch_.Reset();
}

void Connection::CountQueryLocked(bool ok, std::uint64_t total_ns) noexcept {
    const auto relaxed = std::memory_order_relaxed;
    stats_.queries.store(stats_.queries.load(relaxed) + 1u, relaxed);
    if (!ok) {
        stats_.errors.fetch_add(1u, relaxed);
    }
    const std::uint64_t us = total_ns / 1000u;
    stats_.total_us.store(stats_.total_us.load(relaxed) + us, relaxed);
    const std::uint32_t us32 = us > 0x7FFFFFFFu ? 0x7FFFFFFFu : static_cast<std::uint32_t>(us);
    if (us32 > stats_.max_us.load(relaxed)) {
        stats_.max_us.store(us32, relaxed);
    }
}

std::chrono::steady_clock::time_point Connection::NextRetryAt() const noexcept {
    const std::int64_t ns = next_retry_at_ns_.load(std::memory_order_acquire);
    return (ns == 0)
        ? std::chrono::steady_clock::time_point{}
        : std::chrono::steady_clock::time_point(std::chrono::steady_clock::duration(ns));
}

void Connection::ResetBackoffForWorkerRecovery() {
    std::lock_guard<std::mutex> lock(mutex_);
    backoff_step_ = 0;
    next_retry_at_ = {};
    next_retry_at_ns_.store(0, std::memory_order_release);
    last_retry_during_check_at_ = {};
    has_active_backoff_atomic_.store(false, std::memory_order_release);
}

void Connection::SetLastError(unsigned int err_no, std::string err_msg) {
    PublishLastError(err_no, std::move(err_msg));
}

void Connection::ClosePhysicalLocked() {
    if (mysql_) {
        mysql_close(mysql_);
        mysql_ = nullptr;
    }
    connected_ = false;
    connected_atomic_.store(false, std::memory_order_release);
    keepalive_applied_sock_ = kInvalidSocket;
}

bool Connection::IsPermanentConnectError(unsigned int err_no) {
    return err_no == 1044u ||
           err_no == 1045u ||
           err_no == 1049u ||
           err_no == 1130u ||
           err_no == 1698u ||
           err_no == 2026u;
}

void Connection::RecordRetryBackoffLocked(unsigned int err_no, std::chrono::steady_clock::time_point now) {
    if (IsPermanentConnectError(err_no)) {
        next_retry_at_ = now + std::chrono::seconds(kPermanentErrorBackoffSec);
    } else {
        const std::size_t idx = std::min(backoff_step_, kBackoffSeconds.size() - 1u);
        next_retry_at_ = now + std::chrono::seconds(kBackoffSeconds[idx]);
        if (backoff_step_ + 1u < kBackoffSeconds.size()) {
            ++backoff_step_;
        }
    }
    next_retry_at_ns_.store(next_retry_at_.time_since_epoch().count(), std::memory_order_release);
}

void Connection::RecordDisconnectLocked(unsigned int err_no, std::string err_msg, bool advance_backoff) {
    ClosePhysicalLocked();
    last_io_ok_at_ = {};
    PublishLastError(err_no, std::move(err_msg));
    transport_disconnected_atomic_.store(IsTransportDisconnectError(err_no), std::memory_order_release);
    const auto now = std::chrono::steady_clock::now();
    if (disconnect_started_at_.time_since_epoch().count() == 0) {
        disconnect_started_at_ = now;
    }
    if (advance_backoff) {
        RecordRetryBackoffLocked(err_no, now);
        last_retry_during_check_at_ = now;
        has_active_backoff_atomic_.store(true, std::memory_order_release);
    } else {
        next_retry_at_ = {};
        next_retry_at_ns_.store(0, std::memory_order_release);
        has_active_backoff_atomic_.store(false, std::memory_order_release);
    }
}

bool Connection::ApplyTcpKeepalive(std::uintptr_t socket_fd) {
    const my_socket sock = static_cast<my_socket>(socket_fd);
    if (sock == kInvalidSocket) {
        return false;
    }

#ifdef _WIN32
    tcp_keepalive ka{};
    ka.onoff = 1;
    ka.keepalivetime = 60000;     // 60 s idle before first probe
    ka.keepaliveinterval = 10000; // 10 s between probes (Windows Vista+ fixed at 10 probes)
    DWORD bytes_ret = 0;
    return ::WSAIoctl(sock, SIO_KEEPALIVE_VALS, &ka, sizeof(ka), nullptr, 0, &bytes_ret, nullptr, nullptr) == 0;
#else
    int optval = 1;
    if (::setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, &optval, sizeof(optval)) != 0) {
        return false;
    }
#ifdef TCP_KEEPIDLE
    int keepidle = 60;
    ::setsockopt(sock, IPPROTO_TCP, TCP_KEEPIDLE, &keepidle, sizeof(keepidle));
#endif
#ifdef TCP_KEEPINTVL
    int keepintvl = 10;
    ::setsockopt(sock, IPPROTO_TCP, TCP_KEEPINTVL, &keepintvl, sizeof(keepintvl));
#endif
#ifdef TCP_KEEPCNT
    int keepcnt = 6;
    ::setsockopt(sock, IPPROTO_TCP, TCP_KEEPCNT, &keepcnt, sizeof(keepcnt));
#endif
#ifdef TCP_USER_TIMEOUT
    int user_timeout = 120000;
    ::setsockopt(sock, IPPROTO_TCP, TCP_USER_TIMEOUT, &user_timeout, sizeof(user_timeout));
#endif
    return true;
#endif
}

bool Connection::HasIoDeadlineExpiredLocked() const noexcept {
    return io_deadline_.time_since_epoch().count() != 0 &&
           std::chrono::steady_clock::now() >= io_deadline_;
}

int Connection::IoWaitCallback(my_socket sock, my_bool is_read, int timeout_ms) {
    constexpr int kSliceMs = 250;
    Connection* active_conn = g_active_io_connection;
    auto is_cancelled = [active_conn]() noexcept -> bool {
        return active_conn && active_conn->IsCancelRequested();
    };

    if (active_conn && sock != kInvalidSocket && active_conn->keepalive_applied_sock_ != sock) {
#ifdef _WIN32
        const int saved_wsa = ::WSAGetLastError();
#endif
        const int saved_errno = errno;
        if (ApplyTcpKeepalive(static_cast<std::uintptr_t>(sock))) {
            active_conn->keepalive_applied_sock_ = sock;
        }
        errno = saved_errno;
#ifdef _WIN32
        ::WSASetLastError(saved_wsa);
#endif
    }

#ifndef _WIN32
    if (timeout_ms == 0) {
        timeout_ms = -1;
    }
#endif
    const bool infinite = (timeout_ms < 0);
    const bool immediate_poll = (timeout_ms == 0);
    const bool has_conn_deadline = active_conn && active_conn->io_deadline_.time_since_epoch().count() != 0;
    const auto conn_deadline = has_conn_deadline
        ? active_conn->io_deadline_
        : std::chrono::steady_clock::time_point{};

    std::chrono::steady_clock::time_point deadline{};
    if (!infinite && !immediate_poll) {
        deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        if (has_conn_deadline && conn_deadline < deadline) {
            deadline = conn_deadline;
        }
    } else if (has_conn_deadline && !immediate_poll) {
        deadline = conn_deadline;
    }
    const bool has_deadline = (!immediate_poll) && (!infinite || has_conn_deadline);

    for (;;) {
        if (is_cancelled()) {
#ifdef _WIN32
            ::WSASetLastError(WSAETIMEDOUT);
            errno = ETIMEDOUT;
            return SOCKET_ERROR;
#else
            errno = ETIMEDOUT;
            return -1;
#endif
        }

        if (has_conn_deadline && std::chrono::steady_clock::now() >= conn_deadline) {
            active_conn->io_timed_out_ = true;
#ifdef _WIN32
            ::WSASetLastError(WSAETIMEDOUT);
            errno = ETIMEDOUT;
            return SOCKET_ERROR;
#else
            errno = ETIMEDOUT;
            return -1;
#endif
        }

        int slice_ms = kSliceMs;
        if (immediate_poll) {
            slice_ms = 0;
        } else if (has_deadline) {
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline) {
                if (has_conn_deadline && now >= conn_deadline) {
                    active_conn->io_timed_out_ = true;
                }
#ifdef _WIN32
                ::WSASetLastError(WSAETIMEDOUT);
                errno = ETIMEDOUT;
                return SOCKET_ERROR;
#else
                errno = ETIMEDOUT;
                return -1;
#endif
            }
            const auto rem_ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
            slice_ms = static_cast<int>(std::min<long long>(rem_ms > 0 ? rem_ms : 1LL, kSliceMs));
        }

#ifdef _WIN32
        fd_set fds;
        fd_set exc_fds;
        FD_ZERO(&fds);
        FD_ZERO(&exc_fds);
        FD_SET(sock, &fds);
        FD_SET(sock, &exc_fds);

        struct timeval tv{};
        tv.tv_sec = slice_ms / 1000;
        tv.tv_usec = (slice_ms % 1000) * 1000;

        const int rc = ::select(
            0,
            is_read ? &fds : nullptr,
            is_read ? nullptr : &fds,
            &exc_fds,
            &tv);
        if (rc == SOCKET_ERROR) {
            errno = ::WSAGetLastError();
            return SOCKET_ERROR;
        }
        if (rc > 0) {
            if (FD_ISSET(sock, &exc_fds)) {
                int err = 0;
                int len = static_cast<int>(sizeof(err));
                if (::getsockopt(sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len) != SOCKET_ERROR) {
                    ::WSASetLastError(err);
                    errno = err;
                }
                return SOCKET_ERROR;
            }
            return rc;
        }
        if (immediate_poll) {
            ::WSASetLastError(WSAETIMEDOUT);
            errno = ETIMEDOUT;
            return SOCKET_ERROR;
        }
#else
        pollfd pfd{};
        pfd.fd = sock;
        pfd.events = is_read ? POLLIN : POLLOUT;
        const int rc = ::poll(&pfd, 1, slice_ms);
        if (rc == -1) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (rc > 0) {
            return rc;
        }
        if (immediate_poll) {
            errno = ETIMEDOUT;
            return 0;
        }
#endif
    }
}

bool Connection::IsIdleSocketUnhealthy(my_socket sock) {
    if (sock == kInvalidSocket) {
        return true;
    }
#ifdef _WIN32
    WSAPOLLFD pfd{};
    pfd.fd = sock;
    pfd.events = POLLRDNORM | POLLRDBAND;
    const int rc = ::WSAPoll(&pfd, 1, 0);
    if (rc > 0 && (pfd.revents & (POLLRDNORM | POLLRDBAND | POLLERR | POLLHUP | POLLNVAL)) != 0) {
        return true;
    }
    if (rc < 0) {
        return true;
    }
    return false;
#else
    pollfd pfd{};
    pfd.fd = sock;
    pfd.events = POLLIN;
    const int rc = ::poll(&pfd, 1, 0);
    if (rc > 0 && (pfd.revents & (POLLIN | POLLERR | POLLHUP | POLLNVAL)) != 0) {
        return true;
    }
    if (rc < 0) {
        return true;
    }
    return false;
#endif
}

bool Connection::IsTransportDisconnectError(unsigned int err_no) {
    return err_no == CR_CONNECTION_ERROR ||
           err_no == CR_CONN_HOST_ERROR ||
           err_no == CR_UNKNOWN_HOST ||
           err_no == CR_SERVER_GONE_ERROR ||
           err_no == CR_SERVER_LOST ||
           err_no == CR_SERVER_LOST_EXTENDED ||
           err_no == 4031u ||
           err_no == 1927u;
}

bool Connection::IsImmediateRetryError(unsigned int err_no, bool was_in_trans) {
    if (err_no == 4031u || err_no == CR_SERVER_GONE_ERROR) {
        return !was_in_trans;
    }
    return false;
}

bool Connection::ApplyCharsetOnConnectedMysql(MYSQL* conn, std::string_view charset_name) {
    if (!conn || charset_name.empty()) {
        return false;
    }
    if (IsUtf8Alias(charset_name)) {
        static constexpr const char kSetNamesUtf8[] = "SET NAMES utf8";
        if (mysql_real_query(conn, kSetNamesUtf8, static_cast<unsigned long>(sizeof(kSetNamesUtf8) - 1)) != 0) {
            return false;
        }
        if (const MARIADB_CHARSET_INFO* cs = FindConnectorCharset("utf8")) {
            conn->charset = cs;
        }
        escape_charset_ = "utf8";
        server_status_ = conn->server_status;
        escape_no_backslash_ = (server_status_ & SERVER_STATUS_NO_BACKSLASH_ESCAPES) != 0;
        return true;
    }
    std::string cs(charset_name);
    if (mysql_set_character_set(conn, cs.c_str()) != 0) {
        return false;
    }
    const char* active_cs = mysql_character_set_name(conn);
    if (active_cs && active_cs[0] != '\0') {
        escape_charset_ = NormalizePublicCharsetName(active_cs);
    }
    server_status_ = conn->server_status;
    escape_no_backslash_ = (server_status_ & SERVER_STATUS_NO_BACKSLASH_ESCAPES) != 0;
    return true;
}

bool Connection::SyncPendingCharsetStateLocked() {
    std::string next_cs;
    bool has_next = false;
    {
        std::lock_guard<std::mutex> lock(charset_mutex_);
        if (has_pending_charset_) {
            next_cs = std::move(pending_worker_charset_);
            pending_worker_charset_.clear();
            has_pending_charset_ = false;
            has_next = true;
        }
    }
    if (!has_next) {
        return false;
    }

    requested_charset_ = NormalizePublicCharsetName(next_cs);
    if ((!mysql_ || !connected_) && !requested_charset_.empty() &&
        FindConnectorCharset(requested_charset_) != nullptr) {
        escape_charset_ = requested_charset_;
    }
    return true;
}

void Connection::ConsumePendingCharsetLocked() {
    if (!SyncPendingCharsetStateLocked()) {
        return;
    }

    if (mysql_ && connected_) {
        if (!ApplyCharsetOnConnectedMysql(mysql_, requested_charset_)) {
            const char* msg = mysql_error(mysql_);
            Logger::Instance().Log(
                LogLevel::Warning,
                "failed to apply character set '" + requested_charset_ + "': #" +
                    std::to_string(mysql_errno(mysql_)) + " '" +
                    (msg ? msg : "unknown error") + "'");
        }
    }
}

bool Connection::OpenPhysicalConnection(bool is_reconnect) {
    ClosePhysicalLocked();
    if (closed_.load(std::memory_order_acquire)) {
        PublishLastError(CR_SERVER_GONE_ERROR, "connection handle is closing");
        return false;
    }

    MYSQL* mysql = mysql_init(nullptr);
    if (!mysql) {
        std::string oom_msg = "MySQL initialization failed (not enough memory available)";
        PublishLastError(CR_OUT_OF_MEMORY, oom_msg);
        Logger::Instance().Log(LogLevel::Error, oom_msg);
        return false;
    }

    const unsigned int timeout_sec = is_reconnect ? kReconnectTimeoutSec : kInitialConnectTimeoutSec;
    mysql_options(mysql, MYSQL_OPT_CONNECT_TIMEOUT, &timeout_sec);
    mysql_optionsv(mysql, MARIADB_OPT_IO_WAIT, reinterpret_cast<void*>(&Connection::IoWaitCallback));

    const my_bool reconnect_off = 0;
    mysql_options(mysql, MYSQL_OPT_RECONNECT, &reconnect_off);
    mysql_options(mysql, MYSQL_SET_CHARSET_NAME, "latin1");

    if (!options_.ssl_enable) {
        const my_bool zero = 0;
        mysql_options(mysql, MYSQL_OPT_SSL_ENFORCE, &zero);
        mysql_options(mysql, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &zero);
    } else {
        std::string file_err;
        if (!ValidateSslFileExists(options_.ssl_ca_file, file_err) ||
            !ValidateSslFileExists(options_.ssl_cert_file, file_err) ||
            !ValidateSslFileExists(options_.ssl_key_file, file_err)) {
            mysql_close(mysql);
            had_failed_connect_atomic_.store(true, std::memory_order_release);
            last_connect_timed_out_atomic_.store(false, std::memory_order_release);
            RecordDisconnectLocked(CR_SSL_CONNECTION_ERROR, file_err, true);
            if (!is_reconnect || !outage_error_logged_) {
                Logger::Instance().Log(
                    LogLevel::Error,
                    ConnectFailedMessage(file_err));
                outage_error_logged_ = true;
            }
            return false;
        }

#ifdef _WIN32
        const std::string_view tls_protocol = MatchWindowsTlsProtocolToken(options_.ssl_cipher);
        const char* effective_cipher =
            (!tls_protocol.empty() || options_.ssl_cipher.empty()) ? nullptr : options_.ssl_cipher.c_str();
#else
        const char* effective_cipher =
            options_.ssl_cipher.empty() ? nullptr : options_.ssl_cipher.c_str();
#endif

        mysql_ssl_set(
            mysql,
            options_.ssl_key_file.empty() ? nullptr : options_.ssl_key_file.c_str(),
            options_.ssl_cert_file.empty() ? nullptr : options_.ssl_cert_file.c_str(),
            options_.ssl_ca_file.empty() ? nullptr : options_.ssl_ca_file.c_str(),
            options_.ssl_ca_path.empty() ? nullptr : options_.ssl_ca_path.c_str(),
            effective_cipher);

#ifdef _WIN32
        if (!tls_protocol.empty()) {
            mysql_optionsv(mysql, MARIADB_OPT_TLS_VERSION, tls_protocol.data());
        } else if (!options_.ssl_cipher.empty() && !ssl_cipher_warned_) {
            ssl_cipher_warned_ = true;
            for (std::string_view unsupported : FindUnsupportedWindowsSslCiphers(options_.ssl_cipher)) {
                if (!MatchWindowsTlsProtocolToken(unsupported).empty()) {
                    Logger::Instance().Log(
                        LogLevel::Warning,
                        "SSL_CIPHER: '" + std::string(unsupported) +
                            "' is only accepted alone on Windows and was ignored");
                } else {
                    Logger::Instance().Log(
                        LogLevel::Warning,
                        "SSL_CIPHER: cipher '" + std::string(unsupported) +
                            "' is not supported by the Windows TLS backend and was ignored");
                }
            }
        }
#endif

        const my_bool enforce_tls = 1;
        mysql_options(mysql, MYSQL_OPT_SSL_ENFORCE, &enforce_tls);

        // Keep TLS enforcement / verification enabled so servers without CLIENT_SSL cannot downgrade
        // to plaintext; without CA/CA_PATH we override peer-cert verification to accept self-signed TLS.
        const my_bool verify_cert = 1;
        mysql_options(mysql, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &verify_cert);
        if (options_.ssl_ca_file.empty() && options_.ssl_ca_path.empty()) {
            mysql_optionsv(
                mysql,
                MARIADB_OPT_TLS_VERIFICATION_CALLBACK,
                reinterpret_cast<void*>(&AcceptTlsWithoutCaVerification));
        }
    }

    unsigned long connect_flags = 0;
    if (options_.multi_statements) {
        connect_flags |= CLIENT_MULTI_STATEMENTS;
    }

    unsigned int port = EffectivePort();
    std::string connect_host = host_;
    std::string unix_socket;
#ifndef _WIN32
    if (connect_host == "localhost") {
        unix_socket = FindLinuxLocalSocket();
        if (unix_socket.empty()) {
            connect_host = "127.0.0.1";
        }
        if (Logger::Instance().IsEnabled(LogLevel::Info)) {
            Logger::Instance().Log(
                LogLevel::Info,
                unix_socket.empty()
                    ? "localhost: no MySQL Unix socket found; connecting over TCP to 127.0.0.1:" +
                          std::to_string(port)
                    : "localhost: connecting through Unix socket '" + unix_socket +
                          "' (server_port is not used)");
        }
    }
#endif

    const std::chrono::milliseconds usual_limit = std::chrono::seconds(timeout_sec);
    ScopedIoDeadline io_deadline_scope(this, is_reconnect ? PrepareLimit(usual_limit) : usual_limit);

    MYSQL* res = mysql_real_connect(
        mysql,
        connect_host.empty() ? nullptr : connect_host.c_str(),
        user_.empty() ? nullptr : user_.c_str(),
        password_.c_str(),
        database_.empty() ? nullptr : database_.c_str(),
        port,
        unix_socket.empty() ? nullptr : unix_socket.c_str(),
        connect_flags);

    if (!res) {
        const bool deadline_reached = io_timed_out_ || HasIoDeadlineExpiredLocked();
        unsigned int err_no = mysql_errno(mysql) ? mysql_errno(mysql) : CR_CONNECTION_ERROR;
        if (deadline_reached && err_no == CR_SSL_CONNECTION_ERROR) {
            err_no = CR_SERVER_LOST; // OpenSSL: the time ended during the TLS handshake, not a wrong certificate
        }
        const char* err_raw = mysql_error(mysql);
        std::string err_msg = (err_raw && err_raw[0] != '\0') ? err_raw : "unknown connection error";
        const bool timed_out = deadline_reached && !IsPermanentConnectError(err_no);
        mysql_close(mysql);

        had_failed_connect_atomic_.store(true, std::memory_order_release);
        last_connect_timed_out_atomic_.store(timed_out, std::memory_order_release);
        RecordDisconnectLocked(err_no, err_msg, true);
        if (!is_reconnect || !outage_error_logged_) {
            Logger::Instance().Log(
                LogLevel::Error,
                ConnectFailedMessage("#" + std::to_string(err_no) + " '" + err_msg + "'"));
            outage_error_logged_ = true;
        }
        return false;
    }

    if (closed_.load(std::memory_order_acquire)) {
        mysql_close(mysql);
        RecordDisconnectLocked(CR_SERVER_GONE_ERROR, "connection handle is closing", false);
        return false;
    }

    if (options_.ssl_enable) {
        const char* tls_ver = nullptr;
        if (mariadb_get_infov(mysql, MARIADB_CONNECTION_TLS_VERSION, &tls_ver) != 0 ||
            !tls_ver || tls_ver[0] == '\0' || std::string_view(tls_ver) == "Unknown") {
            mysql_close(mysql);
            had_failed_connect_atomic_.store(true, std::memory_order_release);
            last_connect_timed_out_atomic_.store(false, std::memory_order_release);
            RecordDisconnectLocked(CR_SSL_CONNECTION_ERROR, "TLS was enabled, but the connection is not encrypted", true);
            if (!is_reconnect || !outage_error_logged_) {
                Logger::Instance().Log(
                    LogLevel::Error,
                    ConnectFailedMessage("#" + std::to_string(CR_SSL_CONNECTION_ERROR) +
                                         " 'TLS was enabled, but the connection is not encrypted'"));
                outage_error_logged_ = true;
            }
            return false;
        }
    }

    const my_socket raw_sock = mysql_get_socket(mysql);
    if (raw_sock != kInvalidSocket && keepalive_applied_sock_ != raw_sock) {
        if (ApplyTcpKeepalive(static_cast<std::uintptr_t>(raw_sock))) {
            keepalive_applied_sock_ = raw_sock;
        }
    }

    SyncPendingCharsetStateLocked();

    if (!requested_charset_.empty()) {
        if (!ApplyCharsetOnConnectedMysql(mysql, requested_charset_)) {
            if (io_timed_out_ || HasIoDeadlineExpiredLocked() || IsCancelRequested()) {
                const unsigned int err_no = mysql_errno(mysql) ? mysql_errno(mysql) : CR_SERVER_LOST;
                const char* msg = mysql_error(mysql);
                std::string err_msg = (msg && msg[0] != '\0') ? msg : "connection charset setup timed out";
                mysql_close(mysql);
                had_failed_connect_atomic_.store(true, std::memory_order_release);
                last_connect_timed_out_atomic_.store(true, std::memory_order_release);
                RecordDisconnectLocked(err_no, err_msg, true);
                if (!is_reconnect || !outage_error_logged_) {
                    Logger::Instance().Log(
                        LogLevel::Error,
                        ConnectFailedMessage("#" + std::to_string(err_no) + " '" + err_msg + "'"));
                    outage_error_logged_ = true;
                }
                return false;
            }
            const char* msg = mysql_error(mysql);
            Logger::Instance().Log(
                LogLevel::Warning,
                "failed to apply character set '" + requested_charset_ +
                    "' after connect/reconnect: #" + std::to_string(mysql_errno(mysql)) + " '" +
                    (msg ? msg : "unknown error") + "'");
        }
    } else {
#ifdef _WIN32
        ConfigureDefaultWinCharset(
            mysql,
            [this, mysql](std::string_view cs) { return ApplyCharsetOnConnectedMysql(mysql, cs); },
            escape_charset_);
        if (io_timed_out_ || HasIoDeadlineExpiredLocked() || IsCancelRequested()) {
            const unsigned int err_no = mysql_errno(mysql) ? mysql_errno(mysql) : CR_SERVER_LOST;
            const char* msg = mysql_error(mysql);
            std::string err_msg = (msg && msg[0] != '\0') ? msg : "connection charset initialization timed out";
            mysql_close(mysql);
            had_failed_connect_atomic_.store(true, std::memory_order_release);
            last_connect_timed_out_atomic_.store(true, std::memory_order_release);
            RecordDisconnectLocked(err_no, err_msg, true);
            if (!is_reconnect || !outage_error_logged_) {
                Logger::Instance().Log(
                    LogLevel::Error,
                    ConnectFailedMessage("#" + std::to_string(err_no) + " '" + err_msg + "'"));
                outage_error_logged_ = true;
            }
            return false;
        }
#else
        escape_charset_ = "latin1";
#endif
    }

    const bool had_logged_error = outage_error_logged_;
    const auto connected_at = std::chrono::steady_clock::now();
    std::chrono::milliseconds downtime_ms{0};
    if (disconnect_started_at_.time_since_epoch().count() != 0) {
        downtime_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            connected_at - disconnect_started_at_);
    }

    mysql_ = mysql;
    connected_ = true;
    connected_atomic_.store(true, std::memory_order_release);
    transport_disconnected_atomic_.store(false, std::memory_order_release);
    has_active_backoff_atomic_.store(false, std::memory_order_release);
    had_failed_connect_atomic_.store(false, std::memory_order_release);
    last_connect_timed_out_atomic_.store(false, std::memory_order_release);
    reconnect_epoch_.fetch_add(1u, std::memory_order_release);
    PublishLastError(0, {});
    outage_error_logged_ = false;
    disconnect_started_at_ = {};
    backoff_step_ = 0;
    next_retry_at_ = {};
    next_retry_at_ns_.store(0, std::memory_order_release);
    last_retry_during_check_at_ = {};
    server_status_ = mysql_->server_status;
    escape_no_backslash_ = (server_status_ & SERVER_STATUS_NO_BACKSLASH_ESCAPES) != 0;

    if (is_reconnect) {
        LogReconnectLocked(downtime_ms, had_logged_error);
    }
    ever_connected_ = true;
    drop_reported_ = false;
    session_state_used_ = false;

    return true;
}

std::string Connection::Where() const {
    return label_.empty() ? std::string{} : " (" + label_ + " connection)";
}

std::string Connection::ConnectFailedMessage(const std::string& detail) const {
    std::string msg = "establishing connection to MySQL database failed" + Where() + ": " + detail;
    if (options_.auto_reconnect && !closed_.load(std::memory_order_acquire)) {
        msg += "; the plugin keeps trying in the background";
        if (next_retry_at_.time_since_epoch().count() != 0) {
            const auto left = next_retry_at_ - std::chrono::steady_clock::now();
            const long long sec = std::max<long long>(
                1, (std::chrono::duration_cast<std::chrono::milliseconds>(left).count() + 999) / 1000);
            msg += " (next try in " + std::to_string(sec) + " s)";
        }
        msg += " and logs when the connection is back";
    }
    return msg;
}

void Connection::LogReconnectLocked(std::chrono::milliseconds downtime, bool had_logged_error) {
    static constexpr const char kSessionLost[] =
        "; what the script changed on the old connection with SET, USE, LOCK TABLES, PREPARE or CREATE TEMPORARY "
        "TABLE is gone and must be sent again";
    if (had_logged_error || drop_reported_) {
        std::string msg = ever_connected_ ? "connection to the MySQL server restored" : "connected to the MySQL server";
        msg += Where();
        msg += ever_connected_ ? " after " + FormatDowntime(downtime) + " without it"
                               : " after " + FormatDowntime(downtime) + " of retries";
        if (session_state_used_) {
            msg += kSessionLost;
        }
        Logger::Instance().Log(LogLevel::Warning, std::move(msg));
        return;
    }
    // Nothing failed: the server closed a connection that had nothing to do (wait_timeout, KILL, a restart) and
    // the plugin opened it again before a query needed it.
    const LogLevel level = session_state_used_ ? LogLevel::Warning : LogLevel::Info;
    if (!Logger::Instance().IsEnabled(level)) {
        return;
    }
    std::string msg = "the MySQL server closed an idle connection" + Where() +
                      " (wait_timeout, KILL or a restart) and the plugin opened it again in " +
                      FormatDowntime(downtime) + "; no query failed";
    if (session_state_used_) {
        msg += kSessionLost;
    }
    Logger::Instance().Log(level, std::move(msg));
}

bool Connection::TryReconnectWithBackoff(bool worker_check_pending) {
    if (closed_.load(std::memory_order_acquire) || !options_.auto_reconnect) {
        return false;
    }
    const auto now = std::chrono::steady_clock::now();
    if (next_retry_at_.time_since_epoch().count() != 0 && now < next_retry_at_) {
        return false;
    }
    if (worker_check_pending &&
        last_retry_during_check_at_.time_since_epoch().count() != 0 &&
        (now - last_retry_during_check_at_) < std::chrono::seconds(15)) {
        return false;
    }
    if (worker_check_pending) {
        last_retry_during_check_at_ = now;
    } else {
        last_retry_during_check_at_ = {};
    }
    return OpenPhysicalConnection(true);
}

bool Connection::EnsureReadyForQuery(bool worker_check_pending, bool* out_attempted_network) {
    if (out_attempted_network) {
        *out_attempted_network = false;
    }
    if (closed_.load(std::memory_order_acquire)) {
        PublishLastError(CR_SERVER_GONE_ERROR, "connection handle is closing");
        return false;
    }

    if (!connected_ || !mysql_) {
        SyncPendingCharsetStateLocked();
        if (closed_.load(std::memory_order_acquire) || !options_.auto_reconnect) {
            return false;
        }
        const auto now = std::chrono::steady_clock::now();
        const bool wait_backoff =
            next_retry_at_.time_since_epoch().count() != 0 && now < next_retry_at_;
        const bool wait_check_throttle =
            worker_check_pending &&
            last_retry_during_check_at_.time_since_epoch().count() != 0 &&
            (now - last_retry_during_check_at_) < std::chrono::seconds(15);
        if (wait_backoff || wait_check_throttle) {
            return false;
        }
        if (out_attempted_network) {
            *out_attempted_network = true;
        }
        return TryReconnectWithBackoff(worker_check_pending);
    }

    // The idle-socket poll finds a connection the server closed while it sat idle (wait_timeout, KILL, restart).
    // It costs one system call per query, so a query that follows a successful one almost at once goes without it;
    // a close in that gap fails the query the same way as a close during the previous one.
    const bool skip_idle_probe =
        last_io_ok_at_.time_since_epoch().count() != 0 &&
        (std::chrono::steady_clock::now() - last_io_ok_at_) < kIdleProbeSkip;
    last_io_ok_at_ = {};
    const my_socket sock = mysql_get_socket(mysql_);
    if (!skip_idle_probe && IsIdleSocketUnhealthy(sock)) {
        if (out_attempted_network) {
            *out_attempted_network = true;
        }
        io_timed_out_ = false;
        io_deadline_ = std::chrono::steady_clock::now() + PrepareLimit(std::chrono::seconds(kPingTimeoutSec));
        const int ping_rc = mysql_ping(mysql_);
        const bool ping_timed_out = io_timed_out_ || HasIoDeadlineExpiredLocked();
        io_deadline_ = {};
        io_timed_out_ = false;

        if (ping_rc != 0 || ping_timed_out) {
            const bool was_in_trans = (server_status_ & SERVER_STATUS_IN_TRANS) != 0;
            const unsigned int err_no = mysql_errno(mysql_) ? mysql_errno(mysql_) : CR_SERVER_LOST;
            const char* err_raw = mysql_error(mysql_);
            std::string err_msg = (err_raw && err_raw[0] != '\0') ? err_raw : "MySQL server has gone away";
            const std::string detail = "#" + std::to_string(err_no) + " '" + err_msg + "'";
            if (ping_timed_out) {
                had_failed_connect_atomic_.store(true, std::memory_order_release);
                last_connect_timed_out_atomic_.store(true, std::memory_order_release);
            }
            RecordDisconnectLocked(err_no, std::move(err_msg), ping_timed_out);
            if (ping_timed_out && !outage_error_logged_) {
                Logger::Instance().Log(LogLevel::Error, ConnectFailedMessage(detail));
                outage_error_logged_ = true;
            }

            SyncPendingCharsetStateLocked();
            if (was_in_trans || !options_.auto_reconnect || ping_timed_out) {
                return false;
            }
            return OpenPhysicalConnection(true);
        }
        server_status_ = mysql_->server_status;
        escape_no_backslash_ = (server_status_ & SERVER_STATUS_NO_BACKSLASH_ESCAPES) != 0;
    }

    ConsumePendingCharsetLocked();

    return !closed_.load(std::memory_order_acquire);
}

QueryOutcome Connection::ExecuteQuery(
    std::string_view sql,
    bool want_data,
    std::string* movable_sql,
    bool worker_check_pending,
    bool* out_attempted_network) {

    QueryOutcome outcome;
    const auto started = std::chrono::steady_clock::now();
    const auto elapsed_ns = [&started]() {
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count());
    };
    std::lock_guard<std::mutex> lock(mutex_);
    ScopedIoConnection io_scope(this);
    if (out_attempted_network) {
        *out_attempted_network = false;
    }

    try {
        const bool in_trans_before = InTransactionLocked();
        const bool report_lost_transaction = trans_lost_;
        if (report_lost_transaction) {
            trans_lost_ = false;
            PublishLastError(CR_SERVER_GONE_ERROR, "MySQL server has gone away");
        }
        if (report_lost_transaction || !EnsureReadyForQuery(worker_check_pending, out_attempted_network)) {
            outcome.ok = false;
            outcome.not_sent = true;
            GetLastError(outcome.err_no, outcome.err_msg);
            if (outcome.err_no == 0) {
                outcome.err_no = CR_SERVER_GONE_ERROR;
            }
            if (outcome.err_msg.empty()) {
                outcome.err_msg = "not connected to MySQL server";
            }
            if (movable_sql && !movable_sql->empty()) {
                outcome.sql = std::move(*movable_sql);
            } else {
                outcome.sql.assign(sql);
            }
            outcome.total_ns = elapsed_ns();
            stats_.errors.fetch_add(1u, std::memory_order_relaxed);
            FollowTransactionLocked(outcome, sql, in_trans_before);
            return outcome;
        }

        if (out_attempted_network) {
            *out_attempted_network = true;
        }

        const bool prev_in_trans = (server_status_ & SERVER_STATUS_IN_TRANS) != 0;
        std::uint64_t exec_ns = 0;
        unsigned int err_no = 0;
        std::string err_msg;
        bool partial = false;
        bool must_close_conn = false;
        bool failed_on_send = false;

        const auto run_query = [&](AnswerWait* answer_wait) {
            const std::uint32_t timeout_ms = QueryTimeoutMs();
            ScopedIoDeadline deadline(this, std::chrono::milliseconds(timeout_ms));
            auto result = ResultSet::ExecuteAndReadAll(
                mysql_,
                sql,
                want_data,
                exec_ns,
                err_no,
                err_msg,
                partial,
                must_close_conn,
                &failed_on_send,
                movable_sql,
                answer_wait);
            if (io_timed_out_ && err_no != 0) {
                // The error may also be an answer of the database, with the rest of the results still on its way.
                if (err_no < 1000u || (err_no >= 2000u && err_no < 3000u) || err_no >= 5000u) {
                    err_no = CR_SERVER_LOST;
                    err_msg = TimeoutMessage(timeout_ms);
                }
                must_close_conn = true;
                failed_on_send = false;
                // While the deadline is still set, so that the close does not wait for the network either.
                ClosePhysicalLocked();
            }
            return result;
        };
        auto rs = run_query(&answer_wait_);

        if (must_close_conn) {
            RecordDisconnectLocked(err_no, err_msg, false);
        } else if (err_no != 0 && IsTransportDisconnectError(err_no) && !partial && failed_on_send) {
            const bool allow_immediate_retry =
                options_.auto_reconnect && IsImmediateRetryError(err_no, prev_in_trans);
            RecordDisconnectLocked(err_no, err_msg, false);

            if (allow_immediate_retry && !closed_.load(std::memory_order_acquire) && OpenPhysicalConnection(true)) {
                exec_ns = 0;
                err_no = 0;
                err_msg.clear();
                partial = false;
                must_close_conn = false;
                failed_on_send = false;
                rs = run_query(nullptr);

                if (must_close_conn || (err_no != 0 && IsTransportDisconnectError(err_no))) {
                    RecordDisconnectLocked(err_no, err_msg, false);
                }
            }
        } else if (err_no != 0 && IsTransportDisconnectError(err_no)) {
            RecordDisconnectLocked(err_no, err_msg, false);
        }

        if (mysql_ && connected_) {
            if (err_no == 1213u) {
                // A deadlock undoes the whole transaction, but an error answer does not carry the new status.
                mysql_->server_status &= ~static_cast<unsigned int>(SERVER_STATUS_IN_TRANS);
            }
            server_status_ = mysql_->server_status;
            escape_no_backslash_ = (server_status_ & SERVER_STATUS_NO_BACKSLASH_ESCAPES) != 0;
        }

        outcome.exec_ns = exec_ns;
        outcome.total_ns = elapsed_ns();
        outcome.err_no = err_no;
        outcome.err_msg = err_msg;
        outcome.partial_with_error = partial;
        outcome.result = std::move(rs);
        outcome.ok = (err_no == 0);
        CountQueryLocked(outcome.ok, outcome.total_ns);

        if (outcome.ok) {
            last_io_ok_at_ = std::chrono::steady_clock::now();
            if (Logger::Instance().IsEnabled(LogLevel::Info)) {
                const std::uint64_t ms = exec_ns / 1000000ULL;
                const std::uint64_t rem_us = (exec_ns / 1000ULL) - (ms * 1000ULL);
                const std::string_view log_sql =
                    (outcome.result && !outcome.result->ExecutedQuery().empty())
                        ? std::string_view(outcome.result->ExecutedQuery())
                        : sql;
                std::string msg("query \"");
                msg.append(log_sql);
                msg.append("\" successfully executed within ");
                msg.append(std::to_string(ms));
                msg.push_back('.');
                msg.append(std::to_string(rem_us));
                msg.append(" milliseconds");
                Logger::Instance().Log(LogLevel::Info, std::move(msg));
            }
            if (mysql_ && connected_) {
                PublishLastError(0, {});
            }
        } else {
            if (movable_sql && !movable_sql->empty()) {
                outcome.sql = std::move(*movable_sql);
            } else if (outcome.result && !outcome.result->ExecutedQuery().empty()) {
                outcome.sql = outcome.result->StealExecutedQuery();
            } else {
                outcome.sql.assign(sql);
            }
            PublishLastError(err_no, err_msg);
        }
        FollowTransactionLocked(outcome, sql, in_trans_before);
    } catch (const std::exception& ex) {
        std::string preserved_sql;
        if (movable_sql && !movable_sql->empty()) {
            preserved_sql = std::move(*movable_sql);
        } else if (outcome.result && !outcome.result->ExecutedQuery().empty()) {
            preserved_sql = outcome.result->StealExecutedQuery();
        }
        ClosePhysicalLocked();
        outcome.ok = false;
        outcome.result.reset();
        outcome.partial_with_error = false;
        outcome.err_no = CR_OUT_OF_MEMORY;
        outcome.sql = std::move(preserved_sql);
        try {
            std::string err = std::string("query exception: ") + ex.what();
            PublishLastError(CR_OUT_OF_MEMORY, err);
            outcome.err_msg = std::move(err);
            if (outcome.sql.empty() && !sql.empty()) {
                outcome.sql.assign(sql);
            }
        } catch (...) {
            PublishLastError(CR_OUT_OF_MEMORY, {});
            outcome.err_msg.clear();
        }
    } catch (...) {
        std::string preserved_sql;
        if (movable_sql && !movable_sql->empty()) {
            preserved_sql = std::move(*movable_sql);
        } else if (outcome.result && !outcome.result->ExecutedQuery().empty()) {
            preserved_sql = outcome.result->StealExecutedQuery();
        }
        ClosePhysicalLocked();
        outcome.ok = false;
        outcome.result.reset();
        outcome.partial_with_error = false;
        outcome.err_no = CR_UNKNOWN_ERROR;
        PublishLastError(CR_UNKNOWN_ERROR, {});
        outcome.err_msg.clear();
        outcome.sql = std::move(preserved_sql);
        if (outcome.sql.empty() && !sql.empty()) {
            try {
                outcome.sql.assign(sql);
            } catch (...) {
                outcome.sql.clear();
            }
        }
    }

    return outcome;
}

bool Connection::BackslashEscapes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !escape_no_backslash_;
}

bool Connection::EscapeString(std::string_view src, std::string& dest) {
    if (src.empty()) {
        dest.clear();
        return true;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    dest.resize(src.size() * 2u + 1u);

    unsigned long written = 0;
    if (mysql_ && connected_) {
        written = mysql_real_escape_string(
            mysql_, dest.data(), src.data(), static_cast<unsigned long>(src.size()));
    } else {
        // Fallback when disconnected: use cached connection charset without touching network.
        const MARIADB_CHARSET_INFO* cs = FindConnectorCharset(escape_charset_);
        if (!cs) {
            cs = mariadb_get_charset_by_name("latin1");
        }
        MYSQL local_dummy{};
        local_dummy.charset = cs;
        local_dummy.server_status = escape_no_backslash_ ? SERVER_STATUS_NO_BACKSLASH_ESCAPES : 0u;
        written = mysql_real_escape_string(
            &local_dummy, dest.data(), src.data(), static_cast<unsigned long>(src.size()));
    }
    dest.resize(written);
    return true;
}

bool Connection::SetCharset(std::string_view charset, bool& out_should_propagate) {
    out_should_propagate = false;
    if (charset.empty()) {
        return false;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    ScopedIoConnection io_scope(this);
    std::string cs = NormalizePublicCharsetName(charset);

    if (connected_ && mysql_) {
        EnsureReadyForQuery(false, nullptr);
    }

    if (connected_ && mysql_) {
        const std::uint32_t timeout_ms = QueryTimeoutMs();
        ScopedIoDeadline deadline(this, std::chrono::milliseconds(timeout_ms));
        if (!ApplyCharsetOnConnectedMysql(mysql_, cs)) {
            if (CloseAfterTimeoutLocked(timeout_ms)) {
                return false;
            }
            const unsigned int err_no = mysql_errno(mysql_);
            const char* msg = mysql_error(mysql_);
            PublishLastError(err_no, msg ? msg : "failed to set character set");
            return false;
        }
        requested_charset_ = cs;
        PublishLastError(0, {});
        out_should_propagate = true;
        return true;
    }

    PublishLastError(CR_SERVER_GONE_ERROR, "not connected to MySQL server");
    if (FindConnectorCharset(cs) != nullptr) {
        requested_charset_ = cs;
        escape_charset_ = cs;
        out_should_propagate = true;
    }
    return false;
}

void Connection::SetTargetCharset(std::string charset) {
    std::lock_guard<std::mutex> lock(charset_mutex_);
    pending_worker_charset_ = NormalizePublicCharsetName(charset);
    has_pending_charset_ = true;
}

bool Connection::GetCharset(std::string& out_charset) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (mysql_ && connected_) {
        const char* name = mysql_character_set_name(mysql_);
        out_charset = (name && name[0] != '\0') ? NormalizePublicCharsetName(name) : escape_charset_;
        return true;
    }
    return false;
}

bool Connection::GetStatus(
    std::string& out_status,
    bool worker_check_pending,
    bool* out_attempted_network) {

    std::lock_guard<std::mutex> lock(mutex_);
    ScopedIoConnection io_scope(this);
    if (!EnsureReadyForQuery(worker_check_pending, out_attempted_network)) {
        return false;
    }
    if (out_attempted_network) {
        *out_attempted_network = true;
    }
    const std::uint32_t timeout_ms = QueryTimeoutMs();
    ScopedIoDeadline deadline(this, std::chrono::milliseconds(timeout_ms));
    const char* stat = mysql_stat(mysql_);
    const unsigned int err_no = mysql_errno(mysql_);
    if (!stat || err_no != 0) { // the connector returns the text of the error, not a null pointer
        if (CloseAfterTimeoutLocked(timeout_ms)) {
            return false;
        }
        const char* msg = mysql_error(mysql_);
        std::string err_msg = msg ? msg : "mysql_stat failed";
        if (IsTransportDisconnectError(err_no)) {
            RecordDisconnectLocked(err_no, err_msg, false);
            drop_reported_ = true;
        } else {
            PublishLastError(err_no, std::move(err_msg));
        }
        return false;
    }
    out_status = stat;
    return true;
}

void Connection::GetLastError(unsigned int& out_errno, std::string& out_error) const {
    std::lock_guard<std::mutex> lock(error_mutex_);
    out_errno = last_errno_;
    out_error = last_error_;
}

} // namespace mysqlplus::db
