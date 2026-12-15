#pragma once

#include "db/Result.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace mysqlplus::db {

class Connection;

// Tracks parsed statement progress for multi-statement tasks running inside a worker.
class WorkerProgress {
public:
    virtual ~WorkerProgress() = default;
    virtual void AdvanceStatement() = 0;
};

struct QueryOutcome {
    bool ok = false;
    bool partial_with_error = false;
    unsigned int err_no = 0;
    std::string err_msg;
    std::string sql;
    std::shared_ptr<ResultSet> result;
    // Up to the first answer of the database, as in R41-4 (cache_get_query_exec_time).
    std::uint64_t exec_ns = 0;
    // Everything: a reconnect before the query, the answer and all its rows (slow query log, statistics).
    std::uint64_t total_ns = 0;
    // There was no connection, so the database never saw the query.
    bool not_sent = false;
    // For the log: this query ended a transaction that was saved only in part.
    std::string warning;
};

struct QueryTask {
    std::string sql;
    bool want_data = false;
    std::function<void(QueryOutcome&&)> on_complete;
    std::shared_ptr<const std::vector<std::string>> batch_statements;
    std::function<void(Connection&, WorkerProgress&)> batch_runner;
};

} // namespace mysqlplus::db
