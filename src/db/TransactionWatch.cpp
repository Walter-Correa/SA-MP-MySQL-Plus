#include "db/TransactionWatch.hpp"

#include "core/SqlTemplate.hpp"

namespace mysqlplus::db {

namespace {

constexpr std::size_t kMaxQueryChars = 200;

constexpr unsigned int kRecordChanged = 1020; // MariaDB: undoes the whole transaction, as a deadlock does
constexpr unsigned int kNoSuchSavepoint = 1305;

bool IsRoutine(std::string_view word) {
    return word == "CALL" || word == "EXECUTE";
}

bool ChangesRows(std::string_view word) {
    return word == "INSERT" || word == "UPDATE" || word == "DELETE" || word == "REPLACE" || word == "LOAD" ||
           IsRoutine(word);
}

// "BEGIN; INSERT ..." in one text.
bool HasMoreAfterFirst(std::string_view sql) {
    const std::size_t end = sql.find(';');
    return end != std::string_view::npos && sql.find_first_not_of("; \t\r\n", end) != std::string_view::npos;
}

} // namespace

void TransactionWatch::Reset() {
    open_ = false;
    undone_ = false;
    failed_ = 0;
    changes_ = 0;
    saved_alone_ = 0;
    first_failure_.clear();
}

void TransactionWatch::RecordFailure(const Event& e) {
    if (failed_++ != 0) {
        return;
    }
    first_failure_ = "error #" + std::to_string(e.err_no) + " '" + std::string(e.err_msg) + "' in \"" +
                     std::string(e.sql.substr(0, kMaxQueryChars)) + (e.sql.size() > kMaxQueryChars ? "...\"" : "\"");
}

std::string TransactionWatch::PartlySaved() const {
    if (undone_) {
        if (saved_alone_ == 0) {
            return {};
        }
        return "transaction saved only in part: the database had already ended it, so " +
               std::to_string(saved_alone_) +
               (saved_alone_ == 1 ? " query sent after that was" : " queries sent after that were") +
               " saved outside of it. First failure: " + first_failure_;
    }
    if (failed_ == 0 || changes_ == 0) {
        return {};
    }
    return "transaction saved only in part: " + std::to_string(failed_) +
           (failed_ == 1 ? " query" : " queries") +
           " failed before the COMMIT, and the others were saved. First failure: " + first_failure_;
}

std::string TransactionWatch::Track(const Event& e) {
    const std::string word = FirstSqlWord(e.sql);

    if (word == "BEGIN" || word == "START") {
        // Opening a transaction saves the one that was still open.
        std::string warning = (open_ && e.ok && e.in_trans_before && !undone_) ? PartlySaved() : std::string{};
        Reset();
        open_ = !e.ok || e.in_trans_after;
        changes_ = HasMoreAfterFirst(e.sql) ? 1u : 0u;
        if (!e.ok) {
            RecordFailure(e);
            undone_ = !e.in_trans_after;
        }
        return warning;
    }

    if (!open_) {
        if (!e.in_trans_after) {
            return {};
        }
        open_ = true;
    }

    if (word == "COMMIT" || word == "ROLLBACK") {
        if (!e.ok && e.in_trans_after) {
            RecordFailure(e); // still open in the database
            return {};
        }
        if (e.err_no == kNoSuchSavepoint) {
            return {}; // ROLLBACK TO: the savepoint went away with the transaction
        }
        std::string warning =
            (word == "COMMIT" && (e.ok || undone_)) ? PartlySaved() : std::string{};
        Reset();
        open_ = e.in_trans_after; // AND CHAIN, ROLLBACK TO SAVEPOINT
        return warning;
    }

    if (!e.ok) {
        RecordFailure(e);
        if (!e.in_trans_after || e.err_no == kRecordChanged) {
            undone_ = true;
        }
        return {};
    }

    const bool changes = ChangesRows(word);
    if (undone_ && e.in_trans_after) {
        if (e.in_trans_before) {
            undone_ = false; // error 1020 of a table without transactions: nothing was undone
        } else {
            Reset(); // another transaction began (autocommit=0)
            open_ = true;
        }
    } else if (failed_ != 0 && !e.in_trans_after && changes && !IsRoutine(word)) {
        undone_ = true; // such a query does not end a transaction, so the failure had ended it
    }
    if (undone_) {
        if (changes) {
            ++saved_alone_;
        }
        return {};
    }
    if (!e.in_trans_after) {
        // A query that saves the transaction by itself (CREATE TABLE, TRUNCATE...).
        std::string warning = PartlySaved();
        Reset();
        return warning;
    }
    if (changes) {
        ++changes_;
    }
    return {};
}

} // namespace mysqlplus::db
