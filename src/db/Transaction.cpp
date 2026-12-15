#include "db/Transaction.hpp"

#include "core/Logger.hpp"
#include "db/Connection.hpp"

#include <errmsg.h>
#include <chrono>
#include <thread>
#include <utility>

namespace mysqlplus::db {

namespace {

// Errors after which the database asks for the whole transaction again: a deadlock, and a row changed by another
// connection since the transaction read it (MariaDB with innodb_snapshot_isolation).
bool IsConflictError(unsigned int err_no) {
    return err_no == 1213u || err_no == 1020u;
}

void TakeError(TransactionOutcome& out, QueryOutcome&& q, std::string_view sql) {
    out.err_no = q.err_no;
    out.err_msg = std::move(q.err_msg);
    out.err_sql.assign(sql);
}

void RunAttempts(
    Connection& conn,
    const std::vector<std::string>& statements,
    bool repeatable,
    bool want_data,
    const StatementObserver& on_statement,
    TransactionOutcome& out) {

    const auto report = [&](const QueryOutcome& q, const std::string& sql) noexcept {
        try {
            if (on_statement) {
                on_statement(q, sql);
            }
        } catch (...) {
            // Only a log line is lost; the transaction goes on.
        }
    };
    for (std::uint32_t attempt = 1; attempt <= kTransactionMaxAttempts; ++attempt) {
        // Holds the error of the previous attempt until START TRANSACTION works again.
        out.attempts = attempt;
        if (attempt > 1) {
            std::this_thread::sleep_for(std::chrono::milliseconds(25u * attempt));
        }
        if (conn.IsCancelRequested()) {
            out.cancelled = true;
            return;
        }

        if (conn.InTransaction()) {
            Logger::Instance().Log(
                LogLevel::Warning,
                "a transaction opened with mysql_tquery was still open on this connection; "
                "START TRANSACTION saves it before the new one begins");
        }
        QueryOutcome q = conn.ExecuteQuery("START TRANSACTION", false);
        if (!q.warning.empty()) {
            Logger::Instance().Log(LogLevel::Warning, q.warning);
        }
        if (q.err_no != 0) {
            out.cancelled = conn.IsCancelRequested();
            const bool lost_now = Connection::IsTransportDisconnectError(q.err_no) && conn.ShouldAutoReconnect() &&
                                  !conn.HadFailedConnectAtomic();
            if (out.err_no == 0) {
                TakeError(out, std::move(q), "START TRANSACTION");
            }
            // Nothing ran yet. Another try only helps when the connection was lost, not when the database is down.
            if (out.cancelled || !lost_now) {
                return;
            }
            continue;
        }
        out = TransactionOutcome{};
        out.attempts = attempt;

        bool failed = false;
        if (want_data) {
            out.results.reserve(statements.size());
        }
        for (const std::string& sql : statements) {
            q = conn.ExecuteQuery(sql, want_data);
            if (conn.IsCancelRequested()) {
                out.cancelled = true;
                return;
            }
            report(q, sql);
            if (q.err_no != 0) {
                TakeError(out, std::move(q), sql);
                failed = true;
                break;
            }
            if (!conn.InTransaction()) {
                out.err_no = CR_UNKNOWN_ERROR;
                out.err_msg =
                    "this statement ended the transaction by itself, so it and the ones before it are already saved";
                out.err_sql = sql;
                out.results.clear();
                return;
            }
            if (want_data && q.result) {
                out.results.push_back(std::move(q.result));
            }
        }

        bool commit_sent = false;
        if (!failed) {
            q = conn.ExecuteQuery("COMMIT", false);
            if (q.err_no == 0) {
                out.ok = true;
                report(q, "COMMIT");
                return;
            }
            commit_sent = !q.not_sent;
            report(q, "COMMIT");
            TakeError(out, std::move(q), "COMMIT");
        }
        out.results.clear();

        const bool lost = !conn.IsConnectedAtomic();
        if (lost && commit_sent) {
            out.commit_unknown = true;
            return;
        }
        if (!lost) {
            q = conn.ExecuteQuery("ROLLBACK", false);
            if (q.err_no != 0) {
                // The next queries of this connection must not run inside a transaction that nobody ends.
                conn.DropConnection();
            }
        }
        if (!repeatable || (!lost && !IsConflictError(out.err_no))) {
            return;
        }
    }
}

} // namespace

TransactionOutcome RunTransaction(
    Connection& conn,
    const std::vector<std::string>& statements,
    bool repeatable,
    bool want_data,
    const StatementObserver& on_statement) {

    TransactionOutcome out;
    try {
        RunAttempts(conn, statements, repeatable, want_data, on_statement, out);
    } catch (const std::exception&) {
        // Out of memory between two queries. Closing the connection makes the database undo what was sent.
        conn.DropConnection();
        out.ok = false;
        out.results.clear();
        out.err_no = CR_OUT_OF_MEMORY;
        out.err_msg = "out of memory";
        out.err_sql.clear();
    }
    // The callback tells how this transaction ended.
    conn.ForgetTransaction();
    return out;
}

} // namespace mysqlplus::db
