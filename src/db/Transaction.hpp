#pragma once

#include "db/Query.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace mysqlplus::db {

class Connection;

struct TransactionOutcome {
    bool ok = false;
    // The plugin is closing the handle: nothing is reported to the script.
    bool cancelled = false;
    // The connection was lost while COMMIT was running, so the server may or may not have saved the data.
    bool commit_unknown = false;
    unsigned int err_no = 0;
    std::string err_msg;
    std::string err_sql;
    std::uint32_t attempts = 0;
    // One entry per statement when want_data is set and the transaction was saved.
    std::vector<std::shared_ptr<ResultSet>> results;
};

// Sees the outcome of every statement and of COMMIT (worker thread).
using StatementObserver = std::function<void(const QueryOutcome&, const std::string&)>;

// Runs START TRANSACTION, the statements and COMMIT on one connection. The first error runs ROLLBACK and ends it.
// A deadlock and a connection lost before COMMIT undo everything on the server, so the whole transaction runs
// again, up to kTransactionMaxAttempts times. A connection lost during COMMIT is never repeated. A lock wait timeout
// is not repeated either: each wait can take innodb_lock_wait_timeout seconds and holds the queue of the handle.
// repeatable is false when a statement may commit by itself (CALL, several statements in one text): running it
// again could save the same data twice, so only a lost START TRANSACTION is tried again.
inline constexpr std::uint32_t kTransactionMaxAttempts = 3;

TransactionOutcome RunTransaction(
    Connection& conn,
    const std::vector<std::string>& statements,
    bool repeatable,
    bool want_data,
    const StatementObserver& on_statement = nullptr);

} // namespace mysqlplus::db
