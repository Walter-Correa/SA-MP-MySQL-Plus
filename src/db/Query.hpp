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
    std::uint64_t exec_ns = 0;
};

struct QueryTask {
    std::string sql;
    bool want_data = false;
    std::function<void(QueryOutcome&&)> on_complete;
    std::shared_ptr<const std::vector<std::string>> batch_statements;
    std::function<void(Connection&, WorkerProgress&)> batch_runner;
};

} // namespace mysqlplus::db
