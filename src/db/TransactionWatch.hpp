#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace mysqlplus::db {

// Follows the transactions that a script opens by itself (BEGIN ... COMMIT) on one connection and finds the ones that
// were saved only in part: a query failed between BEGIN and COMMIT, or the database undid the first queries (deadlock,
// lost connection) and the next ones were saved one by one. Only the log is affected; no query is changed or stopped.
class TransactionWatch {
public:
    struct Event {
        std::string_view sql;
        bool ok = false;
        // State reported by the database before and after the query.
        bool in_trans_before = false;
        bool in_trans_after = false;
        unsigned int err_no = 0;
        std::string_view err_msg;
    };

    // Returns the warning of a transaction that ended saved only in part, or an empty string. When the database does not
    // tell enough to be sure, there is no warning.
    std::string OnQuery(const Event& e) {
        if (!open_ && e.ok && !e.in_trans_after) {
            return {}; // almost every query of a script
        }
        return Track(e);
    }

    void Reset();

private:
    std::string Track(const Event& e);
    void RecordFailure(const Event& e);
    std::string PartlySaved() const;

    bool open_ = false;   // the script believes that a transaction is open
    bool undone_ = false; // the database already ended it
    std::uint32_t failed_ = 0;
    std::uint32_t changes_ = 0; // that worked inside the transaction
    std::uint32_t saved_alone_ = 0;
    std::string first_failure_;
};

} // namespace mysqlplus::db
