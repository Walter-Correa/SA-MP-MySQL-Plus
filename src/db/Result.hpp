#pragma once

#include "core/IdPool.hpp"

#include <mysql.h>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mysqlplus::db {

enum class ExecTimeUnit {
    Milliseconds = 0,
    Microseconds = 1
};

struct FieldInfo {
    const char* name = "";
    enum_field_types type = MYSQL_TYPE_NULL;
};

struct ResultMemoryBreakdown {
    std::size_t result_obj_bytes = 0;
    std::size_t fields_bytes = 0;
    std::size_t sorted_field_order_bytes = 0;
    std::size_t cell_pages_bytes = 0;
    std::size_t data_blocks_bytes = 0;
    std::size_t resultset_obj_bytes = 0;
    std::size_t query_str_bytes = 0;
};

// Stores a single SQL result set in fixed-address chunks so large 32-bit results
// never require giant contiguous allocations.
class Result {
public:
    Result() = default;
    ~Result() = default;

    Result(const Result&) = delete;
    Result& operator=(const Result&) = delete;

    std::uint64_t RowCount() const { return num_rows_; }
    std::uint32_t FieldCount() const { return num_fields_; }
    std::uint64_t AffectedRows() const { return affected_rows_; }
    std::uint64_t InsertId() const { return insert_id_; }
    std::uint32_t WarningCount() const { return warning_count_; }

    bool GetFieldName(std::uint32_t idx, std::string& out) const;
    bool GetFieldType(std::uint32_t idx, enum_field_types& out) const;

    // Sets out_val to nullptr when SQL NULL; out_val points to '\0'-terminated chunk storage otherwise.
    bool GetValueByIndex(std::uint32_t row, std::uint32_t col, const char*& out_val) const;
    bool GetValueByName(std::uint32_t row, std::string_view field_name, const char*& out_val, bool& out_field_found) const;

    void AccumulateMemory(ResultMemoryBreakdown& out) const noexcept;

    static bool StreamFromMysql(
        MYSQL* conn,
        bool want_data,
        std::unique_ptr<Result>& out_result,
        unsigned int& out_errno,
        std::string& out_error,
        bool& out_must_close_conn);

private:
    const char* StoreString(const char* src, unsigned long len);
    bool AppendCellPointer(const char* ptr);

    static constexpr std::size_t kInitialDataBlockBytes = 192u;
    static constexpr std::size_t kMaxDataBlockBytes = 64u * 1024u;
    static constexpr std::size_t kCellPagePtrs = 16384u;
    static constexpr std::size_t kFieldMapThreshold = 8u;

    std::uint32_t num_fields_ = 0;
    std::uint64_t num_rows_ = 0;
    std::uint64_t affected_rows_ = 0;
    std::uint64_t insert_id_ = 0;
    std::uint32_t warning_count_ = 0;

    std::vector<FieldInfo> fields_;
    mutable std::vector<std::uint32_t> sorted_field_order_;

    struct DataBlock {
        std::unique_ptr<char[]> data;
        std::size_t capacity = 0;
        std::size_t used = 0;
    };
    std::vector<DataBlock> data_blocks_;
    std::vector<std::unique_ptr<const char*[]>> cell_pages_;
    std::size_t page0_cap_ = 0;
    std::uint64_t cell_count_ = 0;
};

// A database on the same machine answers a short query in less time than the system takes to put this thread to sleep
// and wake it up again. So the socket is checked for a few microseconds before the normal wait. When the answers
// take longer (remote database, heavy queries), the check is skipped except for one query in kRetryEvery.
class AnswerWait {
public:
    void Run(my_socket sock);

private:
    static constexpr std::chrono::microseconds kLimit{60};
    static constexpr std::uint32_t kMaxMisses = 8;
    static constexpr std::uint32_t kRetryEvery = 64;

    std::uint32_t misses_ = 0;
    std::uint32_t skipped_ = 0;
};

class ResultSet {
public:
    ResultSet() = default;
    ~ResultSet() = default;

    std::size_t ResultCount() const { return results_.size(); }
    const Result* ActiveResult() const;
    const Result* ResultAt(std::size_t index) const;
    bool SetActiveResult(std::size_t index);

    std::uint64_t ExecutionTime(ExecTimeUnit unit) const;
    const std::string& ExecutedQuery() const { return query_str_; }
    std::string StealExecutedQuery() noexcept { return std::move(query_str_); }
    ResultMemoryBreakdown MeasureMemory() const noexcept;

    static std::shared_ptr<ResultSet> ExecuteAndReadAll(
        MYSQL* conn,
        std::string_view query_str,
        bool want_data,
        std::uint64_t& out_exec_ns,
        unsigned int& out_errno,
        std::string& out_error,
        bool& out_partial_with_error,
        bool& out_must_close_conn,
        bool* out_failed_on_send = nullptr,
        std::string* steal_query_str = nullptr,
        AnswerWait* answer_wait = nullptr);

    // Creates an empty ResultSet (or appends sub-results) for merged/empty file caches.
    static std::shared_ptr<ResultSet> Merge(std::vector<std::shared_ptr<ResultSet>> parts);

private:
    std::vector<std::unique_ptr<Result>> results_;
    std::size_t active_index_ = 0;
    std::uint64_t exec_ns_ = 0;
    std::string query_str_;
};

// Server-thread cache manager (never accessed from worker threads).
class CacheManager {
public:
    static CacheManager& Instance();

    void Reset();

    // Sets a transient (unsaved, id=0) active result during a callback.
    void SetTransientActive(std::shared_ptr<ResultSet> result);

    // Saves a ResultSet persistently (or returns its existing saved ID) and sets it active.
    std::uint32_t SavePersistentAndActivate(std::shared_ptr<ResultSet> result);

    // Saves the currently active result persistently (returns 0 if no active cache).
    std::uint32_t SaveActive(bool& out_had_active);

    bool Delete(std::uint32_t id);
    bool SetActive(std::uint32_t id);
    void UnsetActive();

    // The active cache of the script, put aside while the plugin calls another public of it.
    struct ActiveCache {
        std::shared_ptr<ResultSet> result;
        std::uint32_t id = 0;
    };
    ActiveCache TakeActive();
    void RestoreActive(ActiveCache active);

    bool IsAnyActive() const { return active_result_ != nullptr; }
    bool IsValid(std::uint32_t id) const;
    ResultSet* GetActive() const { return active_result_.get(); }
    // Saved cache by id, or nullptr.
    ResultSet* GetSaved(std::uint32_t id) const;
    std::size_t SavedCount() const { return saved_.size(); }

private:
    CacheManager() = default;

    IdPool pool_;
    std::unordered_map<std::uint32_t, std::shared_ptr<ResultSet>> saved_;
    std::shared_ptr<ResultSet> active_result_;
    std::uint32_t active_id_ = 0;
};

} // namespace mysqlplus::db
