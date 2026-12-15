#ifdef _WIN32
#include <winsock2.h>
#else
#include <poll.h>
#endif

#include "db/Result.hpp"

#include <errmsg.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <new>
#include <thread>

namespace mysqlplus::db {

namespace {

bool IsClientProtocolError(unsigned int err_no) noexcept {
    return (err_no >= 2000u && err_no <= 2999u) || err_no >= 5000u;
}

bool DrainRemainingMysqlResults(MYSQL* conn) {
    if (!conn) {
        return false;
    }
    while (mysql_more_results(conn)) {
        const int rc = mysql_next_result(conn);
        if (rc != 0) {
            if (rc > 0 && IsClientProtocolError(mysql_errno(conn))) {
                return false;
            }
            break;
        }
        if (MYSQL_RES* rem = mysql_use_result(conn)) {
            while (mysql_fetch_row(rem) != nullptr) {
            }
            const unsigned int rem_err = mysql_errno(conn);
            mysql_free_result(rem);
            if (rem_err != 0 && IsClientProtocolError(rem_err)) {
                return false;
            }
        } else if (mysql_field_count(conn) > 0) {
            return false;
        }
    }
    return true;
}

} // namespace

const char* Result::StoreString(const char* src, unsigned long len) {
    if (!src) {
        return nullptr;
    }
    if (len == 0) {
        return "";
    }

    const std::size_t need = static_cast<std::size_t>(len) + 1u;
    if (need < static_cast<std::size_t>(len)) {
        return nullptr;
    }

    if (data_blocks_.empty() || (data_blocks_.back().capacity - data_blocks_.back().used) < need) {
        const std::size_t prev_cap = data_blocks_.empty() ? 0u : data_blocks_.back().capacity;
        const std::size_t next_cap = data_blocks_.empty()
            ? kInitialDataBlockBytes
            : std::min<std::size_t>(kMaxDataBlockBytes, prev_cap + std::max<std::size_t>(prev_cap / 2u, 64u));
        const std::size_t cap = std::max<std::size_t>(next_cap, need);
        DataBlock blk;
        // Allocate uninitialized storage; every stored string byte + NUL is overwritten immediately.
        blk.data = std::unique_ptr<char[]>(new char[cap]);
        blk.capacity = cap;
        blk.used = 0;
        data_blocks_.push_back(std::move(blk));
    }

    DataBlock& blk = data_blocks_.back();
    char* dst = blk.data.get() + blk.used;
    std::memcpy(dst, src, len);
    dst[len] = '\0';
    blk.used += need;
    return dst;
}

bool Result::AppendCellPointer(const char* ptr) {
    const std::uint64_t page_idx = cell_count_ / kCellPagePtrs;
    const std::size_t elem_idx = static_cast<std::size_t>(cell_count_ % kCellPagePtrs);
    if (page_idx > static_cast<std::uint64_t>((std::numeric_limits<std::size_t>::max)())) {
        return false;
    }

    if (cell_pages_.empty()) {
        const std::size_t init_cap = std::min<std::size_t>(
            kCellPagePtrs,
            std::max<std::size_t>(static_cast<std::size_t>(num_fields_) * 2u, 4u));
        cell_pages_.push_back(std::unique_ptr<const char*[]>(new const char*[init_cap]));
        page0_cap_ = init_cap;
    } else if (page_idx == 0 && elem_idx >= page0_cap_) {
        const std::size_t grown_cap = std::min<std::size_t>(
            kCellPagePtrs,
            std::max<std::size_t>(
                page0_cap_ + std::max<std::size_t>(page0_cap_ / 2u, 4u),
                page0_cap_ + static_cast<std::size_t>(num_fields_)));
        std::unique_ptr<const char*[]> grown(new const char*[grown_cap]);
        std::memcpy(grown.get(), cell_pages_[0].get(), page0_cap_ * sizeof(const char*));
        cell_pages_[0] = std::move(grown);
        page0_cap_ = grown_cap;
    } else if (page_idx >= cell_pages_.size()) {
        cell_pages_.push_back(std::unique_ptr<const char*[]>(new const char*[kCellPagePtrs]));
    }

    cell_pages_[static_cast<std::size_t>(page_idx)][elem_idx] = ptr;
    ++cell_count_;
    return true;
}

bool Result::GetFieldName(std::uint32_t idx, std::string& out) const {
    if (idx >= num_fields_) {
        return false;
    }
    out = fields_[idx].name ? fields_[idx].name : "";
    return true;
}

bool Result::GetFieldType(std::uint32_t idx, enum_field_types& out) const {
    if (idx >= num_fields_) {
        return false;
    }
    out = fields_[idx].type;
    return true;
}

bool Result::GetValueByIndex(std::uint32_t row, std::uint32_t col, const char*& out_val) const {
    if (static_cast<std::uint64_t>(row) >= num_rows_ || col >= num_fields_) {
        return false;
    }
    const std::uint64_t linear =
        static_cast<std::uint64_t>(row) * static_cast<std::uint64_t>(num_fields_) + static_cast<std::uint64_t>(col);
    const std::uint64_t page_idx = linear / kCellPagePtrs;
    const std::size_t elem_idx = static_cast<std::size_t>(linear % kCellPagePtrs);
    out_val = cell_pages_[static_cast<std::size_t>(page_idx)][elem_idx];
    return true;
}

bool Result::GetValueByName(std::uint32_t row, std::string_view field_name, const char*& out_val, bool& out_field_found) const {
    out_field_found = false;
    if (static_cast<std::uint64_t>(row) >= num_rows_ || field_name.empty()) {
        return false;
    }

    if (num_fields_ > kFieldMapThreshold) {
        if (sorted_field_order_.empty()) {
            sorted_field_order_.resize(num_fields_);
            for (std::uint32_t f = 0; f < num_fields_; ++f) {
                sorted_field_order_[f] = f;
            }
            std::stable_sort(
                sorted_field_order_.begin(),
                sorted_field_order_.end(),
                [this](std::uint32_t a, std::uint32_t b) {
                    return std::strcmp(fields_[a].name, fields_[b].name) < 0;
                });
        }
        auto cmp_sv = [](const char* s, std::string_view key) noexcept -> int {
            const int c = std::strncmp(s, key.data(), key.size());
            if (c != 0) return c;
            return (s[key.size()] == '\0') ? 0 : 1;
        };
        const auto it = std::lower_bound(
            sorted_field_order_.begin(),
            sorted_field_order_.end(),
            field_name,
            [this, &cmp_sv](std::uint32_t idx, std::string_view key) {
                return cmp_sv(fields_[idx].name, key) < 0;
            });
        if (it == sorted_field_order_.end() || cmp_sv(fields_[*it].name, field_name) != 0) {
            return false;
        }
        out_field_found = true;
        return GetValueByIndex(row, *it, out_val);
    }

    for (std::uint32_t i = 0; i < num_fields_; ++i) {
        if (std::string_view(fields_[i].name) == field_name) {
            out_field_found = true;
            return GetValueByIndex(row, i, out_val);
        }
    }
    return false;
}

bool Result::StreamFromMysql(
    MYSQL* conn,
    bool want_data,
    std::unique_ptr<Result>& out_result,
    unsigned int& out_errno,
    std::string& out_error,
    bool& out_must_close_conn) {

    out_result.reset();
    out_errno = 0;
    out_error.clear();
    out_must_close_conn = false;

    if (!conn) {
        out_errno = CR_UNKNOWN_ERROR;
        out_error = "invalid MySQL connection handle";
        out_must_close_conn = true;
        return false;
    }

    MYSQL_RES* res = mysql_use_result(conn);
    if (!res) {
        const unsigned int fc = mysql_field_count(conn);
        if (fc == 0) {
            if (want_data) {
                try {
                    auto r = std::make_unique<Result>();
                    r->warning_count_ = mysql_warning_count(conn);
                    r->affected_rows_ = static_cast<std::uint64_t>(mysql_affected_rows(conn));
                    r->insert_id_ = static_cast<std::uint64_t>(mysql_insert_id(conn));
                    out_result = std::move(r);
                } catch (const std::exception& ex) {
                    out_errno = CR_OUT_OF_MEMORY;
                    out_error = std::string("out of memory while storing result: ") + ex.what();
                    out_must_close_conn = true;
                    return false;
                } catch (...) {
                    out_errno = CR_OUT_OF_MEMORY;
                    out_error = "out of memory while storing result";
                    out_must_close_conn = true;
                    return false;
                }
            }
            return true;
        }
        out_errno = mysql_errno(conn);
        const char* msg = mysql_error(conn);
        out_error = msg ? msg : "mysql_use_result failed";
        out_must_close_conn = true;
        return false;
    }

    auto free_res = [&]() {
        if (res) {
            mysql_free_result(res);
            res = nullptr;
        }
    };

    try {
        const unsigned int num_fields = mysql_num_fields(res);
        std::unique_ptr<Result> r;

        if (want_data) {
            r = std::make_unique<Result>();
            r->num_fields_ = num_fields;
            r->affected_rows_ = 0;
            r->insert_id_ = 0;
            r->fields_.reserve(num_fields);

            MYSQL_FIELD* fields = mysql_fetch_fields(res);
            for (unsigned int f = 0; f < num_fields; ++f) {
                const char* raw_name = (fields && fields[f].name) ? fields[f].name : "";
                const unsigned long raw_len = (fields && fields[f].name)
                    ? static_cast<unsigned long>(fields[f].name_length)
                    : 0ul;
                const char* stored_name = r->StoreString(raw_name, raw_len);
                if (!stored_name) {
                    out_errno = CR_OUT_OF_MEMORY;
                    out_error = "out of memory while storing field metadata";
                    out_must_close_conn = true;
                    free_res();
                    return false;
                }
                const enum_field_types ftype = fields ? fields[f].type : MYSQL_TYPE_NULL;
                r->fields_.push_back(FieldInfo{stored_name, ftype});
            }
        }

        while (true) {
            MYSQL_ROW row = mysql_fetch_row(res);
            if (!row) {
                break;
            }
            if (!want_data) {
                continue;
            }

            if (r->num_rows_ >= static_cast<std::uint64_t>((std::numeric_limits<std::uint32_t>::max)())) {
                out_errno = CR_OUT_OF_MEMORY;
                out_error = "row count exceeds 32-bit addressable range";
                out_must_close_conn = true;
                free_res();
                return false;
            }

            const std::uint64_t next_cells = r->cell_count_ + static_cast<std::uint64_t>(num_fields);
            if (next_cells < r->cell_count_ ||
                next_cells > static_cast<std::uint64_t>((std::numeric_limits<std::size_t>::max)()) / sizeof(const char*)) {
                out_errno = CR_OUT_OF_MEMORY;
                out_error = "result memory size overflow";
                out_must_close_conn = true;
                free_res();
                return false;
            }

            unsigned long* lengths = mysql_fetch_lengths(res);
            if (!lengths && num_fields > 0) {
                out_errno = CR_UNKNOWN_ERROR;
                out_error = "mysql_fetch_lengths failed";
                out_must_close_conn = true;
                free_res();
                return false;
            }

            for (unsigned int f = 0; f < num_fields; ++f) {
                const char* stored = nullptr;
                if (row[f] != nullptr) {
                    stored = r->StoreString(row[f], lengths[f]);
                    if (!stored) {
                        out_errno = CR_OUT_OF_MEMORY;
                        out_error = "out of memory while storing result field";
                        out_must_close_conn = true;
                        free_res();
                        return false;
                    }
                }
                if (!r->AppendCellPointer(stored)) {
                    out_errno = CR_OUT_OF_MEMORY;
                    out_error = "out of memory while indexing result cell";
                    out_must_close_conn = true;
                    free_res();
                    return false;
                }
            }
            ++r->num_rows_;
        }

        const unsigned int stream_err = mysql_errno(conn);
        if (stream_err != 0) {
            out_errno = stream_err;
            const char* msg = mysql_error(conn);
            out_error = msg ? msg : "error reading result row";
            // Close physical connection only on client/protocol errors (2000-2999, >=5000);
            // server SQL errors (e.g. 1205, 1317, 1690, 1969) keep the session and transaction alive.
            out_must_close_conn = IsClientProtocolError(stream_err);
            free_res();
            return false;
        }

        // For mysql_use_result(), the server's final EOF packet carrying the total
        // warning count arrives only after the last mysql_fetch_row() completes.
        if (want_data && r) {
            r->warning_count_ = mysql_warning_count(conn);
            out_result = std::move(r);
        }
        free_res();
        return true;
    } catch (const std::exception& ex) {
        free_res();
        out_errno = CR_OUT_OF_MEMORY;
        out_error = std::string("failed while allocating result: ") + ex.what();
        out_must_close_conn = true;
        return false;
    } catch (...) {
        free_res();
        out_errno = CR_OUT_OF_MEMORY;
        out_error = "unknown failure while allocating result";
        out_must_close_conn = true;
        return false;
    }
}

const Result* ResultSet::ActiveResult() const {
    return ResultAt(active_index_);
}

const Result* ResultSet::ResultAt(std::size_t index) const {
    if (index >= results_.size()) {
        return nullptr;
    }
    return results_[index].get();
}

bool ResultSet::SetActiveResult(std::size_t index) {
    if (index >= results_.size()) {
        return false;
    }
    active_index_ = index;
    return true;
}

std::uint64_t ResultSet::ExecutionTime(ExecTimeUnit unit) const {
    if (unit == ExecTimeUnit::Milliseconds) {
        return exec_ns_ / 1000000ULL;
    }
    return exec_ns_ / 1000ULL;
}

void Result::AccumulateMemory(ResultMemoryBreakdown& out) const noexcept {
    out.result_obj_bytes += sizeof(Result);
    out.fields_bytes += fields_.capacity() * sizeof(FieldInfo);
    out.sorted_field_order_bytes += sorted_field_order_.capacity() * sizeof(std::uint32_t);
    out.cell_pages_bytes += cell_pages_.capacity() * sizeof(std::unique_ptr<const char*[]>);
    if (!cell_pages_.empty()) {
        out.cell_pages_bytes += page0_cap_ * sizeof(const char*);
        if (cell_pages_.size() > 1u) {
            out.cell_pages_bytes += (cell_pages_.size() - 1u) * kCellPagePtrs * sizeof(const char*);
        }
    }
    out.data_blocks_bytes += data_blocks_.capacity() * sizeof(DataBlock);
    for (const auto& b : data_blocks_) {
        out.data_blocks_bytes += b.capacity;
    }
}

ResultMemoryBreakdown ResultSet::MeasureMemory() const noexcept {
    ResultMemoryBreakdown out;
    out.resultset_obj_bytes = sizeof(ResultSet) + results_.capacity() * sizeof(std::unique_ptr<Result>);
    if (query_str_.capacity() > 15u) {
        out.query_str_bytes = query_str_.capacity() + 1u;
    }
    for (const auto& r : results_) {
        if (r) {
            r->AccumulateMemory(out);
        }
    }
    return out;
}

void AnswerWait::Run(my_socket sock) {
    static const bool multi_core = std::thread::hardware_concurrency() > 1u;
    if (!multi_core || (misses_ >= kMaxMisses && ++skipped_ % kRetryEvery != 0)) {
        return;
    }
    const auto end = std::chrono::steady_clock::now() + kLimit;
    do {
#ifdef _WIN32
        WSAPOLLFD pfd{};
        pfd.fd = sock;
        pfd.events = POLLRDNORM;
        const int rc = ::WSAPoll(&pfd, 1, 0);
#else
        pollfd pfd{};
        pfd.fd = sock;
        pfd.events = POLLIN;
        const int rc = ::poll(&pfd, 1, 0);
#endif
        if (rc != 0) {
            misses_ = 0;
            return;
        }
    } while (std::chrono::steady_clock::now() < end);
    if (misses_ < kMaxMisses) {
        ++misses_;
    }
}

std::shared_ptr<ResultSet> ResultSet::ExecuteAndReadAll(
    MYSQL* conn,
    std::string_view query_str,
    bool want_data,
    std::uint64_t& out_exec_ns,
    unsigned int& out_errno,
    std::string& out_error,
    bool& out_partial_with_error,
    bool& out_must_close_conn,
    bool* out_failed_on_send,
    std::string* steal_query_str,
    AnswerWait* answer_wait) {

    out_exec_ns = 0;
    out_errno = 0;
    out_error.clear();
    out_partial_with_error = false;
    out_must_close_conn = false;
    if (out_failed_on_send) {
        *out_failed_on_send = false;
    }

    if (!conn) {
        out_errno = CR_UNKNOWN_ERROR;
        out_error = "invalid MySQL connection handle";
        out_must_close_conn = true;
        return nullptr;
    }

    try {
        const auto t0 = std::chrono::steady_clock::now();
        int qrc = mysql_send_query(conn, query_str.data(), static_cast<unsigned long>(query_str.size()));
        if (qrc == 0) {
            if (answer_wait) {
                answer_wait->Run(mysql_get_socket(conn));
            }
            qrc = mysql_read_query_result(conn);
        }
        const auto t1 = std::chrono::steady_clock::now();
        out_exec_ns = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());

        if (qrc != 0) {
            out_errno = mysql_errno(conn);
            const char* msg = mysql_error(conn);
            out_error = msg ? msg : "mysql_real_query failed";
            if (out_failed_on_send) {
                *out_failed_on_send = true;
            }
            if (out_errno == CR_COMMANDS_OUT_OF_SYNC || out_errno == CR_MALFORMED_PACKET) {
                out_must_close_conn = true;
            }
            return nullptr;
        }

        auto rs = std::make_shared<ResultSet>();
        rs->exec_ns_ = out_exec_ns;

        // First result set
        std::unique_ptr<Result> first_res;
        if (!Result::StreamFromMysql(conn, want_data, first_res, out_errno, out_error, out_must_close_conn)) {
            if (!out_must_close_conn && !DrainRemainingMysqlResults(conn)) {
                out_must_close_conn = true;
            }
            if (out_errno == CR_COMMANDS_OUT_OF_SYNC || out_errno == CR_MALFORMED_PACKET) {
                out_must_close_conn = true;
            }
            return nullptr;
        }
        if (want_data && first_res) {
            rs->results_.push_back(std::move(first_res));
        }

        // Subsequent results in multi-statement / stored-procedure calls
        while (true) {
            const int next_rc = mysql_next_result(conn);
            if (next_rc == -1) {
                break;
            }
            if (next_rc > 0) {
                out_errno = mysql_errno(conn);
                const char* msg = mysql_error(conn);
                out_error = msg ? msg : "mysql_next_result failed";
                out_partial_with_error = true;
                if (IsClientProtocolError(out_errno)) {
                    out_must_close_conn = true;
                } else if (!DrainRemainingMysqlResults(conn)) {
                    out_must_close_conn = true;
                }
                rs->query_str_.assign(query_str);
                return rs;
            }

            std::unique_ptr<Result> sub_res;
            if (!Result::StreamFromMysql(conn, want_data, sub_res, out_errno, out_error, out_must_close_conn)) {
                out_partial_with_error = true;
                if (IsClientProtocolError(out_errno)) {
                    out_must_close_conn = true;
                } else if (!out_must_close_conn && !DrainRemainingMysqlResults(conn)) {
                    out_must_close_conn = true;
                }
                rs->query_str_.assign(query_str);
                return rs;
            }
            if (want_data && sub_res) {
                rs->results_.push_back(std::move(sub_res));
            }
        }

        if (steal_query_str) {
            rs->query_str_ = std::move(*steal_query_str);
        } else {
            rs->query_str_.assign(query_str);
        }
        return rs;
    } catch (const std::exception& ex) {
        out_errno = CR_OUT_OF_MEMORY;
        out_error = std::string("query result exception: ") + ex.what();
        out_must_close_conn = true;
        return nullptr;
    } catch (...) {
        out_errno = CR_UNKNOWN_ERROR;
        out_error = "unknown query result exception";
        out_must_close_conn = true;
        return nullptr;
    }
}

std::shared_ptr<ResultSet> ResultSet::Merge(std::vector<std::shared_ptr<ResultSet>> parts) {
    auto merged = std::make_shared<ResultSet>();
    for (auto& part : parts) {
        if (!part) {
            continue;
        }
        merged->exec_ns_ += part->exec_ns_;
        for (auto& res : part->results_) {
            if (res) {
                merged->results_.push_back(std::move(res));
            }
        }
        part->results_.clear();
    }
    return merged;
}

CacheManager& CacheManager::Instance() {
    static CacheManager instance;
    return instance;
}

void CacheManager::Reset() {
    pool_.Reset();
    saved_.clear();
    active_result_.reset();
    active_id_ = 0;
}

void CacheManager::SetTransientActive(std::shared_ptr<ResultSet> result) {
    active_result_ = std::move(result);
    active_id_ = 0;
}

std::uint32_t CacheManager::SavePersistentAndActivate(std::shared_ptr<ResultSet> result) {
    if (!result) {
        active_result_.reset();
        active_id_ = 0;
        return 0;
    }
    const std::uint32_t id = pool_.Acquire();
    saved_[id] = result;
    active_result_ = std::move(result);
    active_id_ = id;
    return id;
}

std::uint32_t CacheManager::SaveActive(bool& out_had_active) {
    if (!active_result_) {
        out_had_active = false;
        return 0;
    }
    out_had_active = true;
    if (active_id_ != 0 && saved_.find(active_id_) != saved_.end()) {
        return active_id_;
    }
    const std::uint32_t id = pool_.Acquire();
    saved_[id] = active_result_;
    active_id_ = id;
    return id;
}

bool CacheManager::Delete(std::uint32_t id) {
    auto it = saved_.find(id);
    if (it == saved_.end()) {
        return false;
    }
    if (active_id_ == id) {
        active_id_ = 0;
        active_result_.reset();
    }
    saved_.erase(it);
    pool_.Release(id);
    return true;
}

bool CacheManager::SetActive(std::uint32_t id) {
    auto it = saved_.find(id);
    if (it == saved_.end()) {
        return false;
    }
    active_result_ = it->second;
    active_id_ = id;
    return true;
}

void CacheManager::UnsetActive() {
    active_result_.reset();
    active_id_ = 0;
}

CacheManager::ActiveCache CacheManager::TakeActive() {
    ActiveCache active{std::move(active_result_), active_id_};
    UnsetActive();
    return active;
}

void CacheManager::RestoreActive(ActiveCache active) {
    if (active.id != 0 && GetSaved(active.id) != active.result.get()) {
        UnsetActive(); // deleted meanwhile
        return;
    }
    active_result_ = std::move(active.result);
    active_id_ = active.id;
}

ResultSet* CacheManager::GetSaved(std::uint32_t id) const {
    auto it = saved_.find(id);
    return it != saved_.end() ? it->second.get() : nullptr;
}

bool CacheManager::IsValid(std::uint32_t id) const {
    return id != 0 && saved_.find(id) != saved_.end();
}

} // namespace mysqlplus::db
