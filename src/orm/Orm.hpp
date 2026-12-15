#pragma once

#include "core/IdPool.hpp"
#include "db/Handle.hpp"
#include "db/Result.hpp"

#include <amx/amx.h>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace mysqlplus::orm {

enum class OrmVariableType {
    Invalid = 0,
    Int,
    Float,
    String
};

enum class OrmErrno : cell {
    Invalid = 0,
    Ok = 1,
    NoData = 2
};

enum class OrmQueryType {
    Invalid = 0,
    Select,
    Update,
    Insert,
    Delete,
    Save
};

class OrmVariable {
public:
    OrmVariable() = default;
    OrmVariable(
        std::uint64_t id,
        OrmVariableType type,
        std::string name,
        AMX* amx,
        std::uint64_t generation,
        cell amx_addr,
        std::size_t var_maxlen = 0);

    bool IsValid() const { return type_ != OrmVariableType::Invalid; }
    std::uint64_t Id() const { return id_; }
    OrmVariableType Type() const { return type_; }
    const std::string& Name() const { return name_; }
    AMX* Amx() const { return amx_; }
    std::uint64_t Generation() const { return generation_; }
    cell AmxAddr() const { return amx_addr_; }

    // Resolves the live Pawn address only if the originating AMX generation is still loaded.
    cell* ResolveAddr() const;

    // The value that stands for NULL in the script variable. Text variables use an empty text.
    void SetNullValue(cell null_value);

    bool GetFirstCell(cell& out_val) const;
    void ClearFirstCell(bool is_key = false) const;

    bool GetValueAsString(
        const std::shared_ptr<db::Handle>& handle,
        std::string& dest,
        std::uint32_t orm_id,
        std::string_view table_name) const;
    // Appends the value to the query as a literal: between quotes, or NULL.
    bool AppendLiteral(
        const std::shared_ptr<db::Handle>& handle,
        std::string& sql,
        std::uint32_t orm_id,
        std::string_view table_name) const;
    void SetValue(
        const char* value,
        std::uint32_t orm_id,
        std::string_view table_name,
        bool is_key = false) const;

private:
    bool HoldsNull() const;

    std::uint64_t id_ = 0;
    OrmVariableType type_ = OrmVariableType::Invalid;
    std::string name_;
    AMX* amx_ = nullptr;
    std::uint64_t generation_ = 0;
    cell amx_addr_ = 0;
    std::size_t var_maxlen_ = 0;
    bool nullable_ = false;
    cell null_value_ = 0;
};

class OrmInstance {
public:
    OrmInstance(
        std::uint32_t id,
        std::uint32_t handle_id,
        std::string table,
        AMX* owner_amx,
        std::uint64_t owner_generation);

    std::uint32_t Id() const { return id_; }
    std::uint32_t HandleId() const { return handle_id_; }
    const std::string& Table() const { return table_; }

    bool IsDestroyed() const { return destroyed_; }
    void MarkDestroyed() { destroyed_ = true; }

    OrmErrno LastErrno() const { return last_errno_; }
    void ResetErrno() { last_errno_ = OrmErrno::Ok; }

    bool AddVariable(
        AMX* amx,
        OrmVariableType type,
        std::string_view name,
        cell amx_addr,
        cell var_maxlen,
        std::string& out_err);
    bool RemoveVariable(std::string_view name, std::string& out_err);
    void ClearAllVariables();
    bool SetKeyVariable(std::string_view name, std::string& out_err);
    bool SetNullValue(std::string_view name, cell null_value, std::string& out_err);

    OrmQueryType DetermineSaveQueryType() const;
    bool GenerateQuery(
        OrmQueryType type,
        const std::shared_ptr<db::Handle>& handle,
        std::string& out_sql,
        std::vector<std::uint64_t>& out_bound_var_ids,
        std::string& out_err,
        const std::vector<std::string>* update_columns = nullptr) const;

    void ApplySelectResult(
        const db::Result* result,
        const std::vector<std::uint64_t>& bound_var_ids,
        std::uint32_t row_idx = 0);
    bool ApplyCacheResult(const db::Result* result, std::uint32_t row_idx = 0);
    bool UpdateKeyValue(const db::Result* result);

    bool ShouldDestroyOnAmxUnload(AMX* unloaded_amx) const;

private:
    const OrmVariable* FindVariableById(std::uint64_t id) const;
    bool HasVariableName(std::string_view name) const;
    void AppendVariableColumnList(std::string& sql) const;

    std::uint32_t id_ = 0;
    std::uint32_t handle_id_ = 0;
    std::string table_;
    AMX* owner_amx_ = nullptr;
    std::uint64_t owner_generation_ = 0;
    bool destroyed_ = false;
    OrmErrno last_errno_ = OrmErrno::Ok;
    std::uint64_t next_var_id_ = 1;
    std::vector<OrmVariable> variables_;
    OrmVariable key_variable_;
};

class OrmManager {
public:
    static OrmManager& Instance();

    OrmManager(const OrmManager&) = delete;
    OrmManager& operator=(const OrmManager&) = delete;

    std::uint32_t Create(
        AMX* amx,
        std::uint32_t handle_id,
        std::string table,
        std::string& out_err);
    std::shared_ptr<OrmInstance> Get(std::uint32_t id) const;
    bool Destroy(std::uint32_t id);
    void OnAmxUnload(AMX* amx);
    void Clear();

private:
    OrmManager() = default;

    IdPool pool_;
    std::unordered_map<std::uint32_t, std::shared_ptr<OrmInstance>> instances_;
};

} // namespace mysqlplus::orm
