#include "orm/Orm.hpp"

#include "amx/AmxString.hpp"
#include "amx/ScriptRegistry.hpp"
#include "core/Logger.hpp"
#include "core/Numeric.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace mysqlplus::orm {

namespace {

std::string FormatOrmContext(std::uint32_t orm_id, std::string_view table_name) {
    return " (orm id '" + std::to_string(orm_id) + "', table '" + std::string(table_name) + "')";
}

} // namespace

OrmVariable::OrmVariable(
    std::uint64_t id,
    OrmVariableType type,
    std::string name,
    AMX* amx,
    std::uint64_t generation,
    cell amx_addr,
    std::size_t var_maxlen)
    : id_(id)
    , type_(type)
    , name_(std::move(name))
    , amx_(amx)
    , generation_(generation)
    , amx_addr_(amx_addr)
    , var_maxlen_(var_maxlen) {
}

cell* OrmVariable::ResolveAddr() const {
    if (!IsValid() || !amx_ || generation_ == 0) {
        return nullptr;
    }
    if (!ScriptRegistry::Instance().IsValid(amx_, generation_)) {
        return nullptr;
    }
    if (amx_addr_ < 0 || amx_->stp <= 0 ||
        static_cast<std::size_t>(amx_addr_) >= static_cast<std::size_t>(amx_->stp)) {
        return nullptr;
    }
    cell* ptr = nullptr;
    if (amx_GetAddr(amx_, amx_addr_, &ptr) != AMX_ERR_NONE || !ptr) {
        return nullptr;
    }
    return ptr;
}

bool OrmVariable::GetFirstCell(cell& out_val) const {
    cell* ptr = ResolveAddr();
    if (!ptr) {
        return false;
    }
    out_val = *ptr;
    return true;
}

void OrmVariable::ClearFirstCell(bool is_key) const {
    if (cell* ptr = ResolveAddr()) {
        *ptr = is_key ? 0 : null_value_;
    }
}

void OrmVariable::SetNullValue(cell null_value) {
    nullable_ = true;
    null_value_ = (type_ == OrmVariableType::String) ? 0 : null_value;
}

bool OrmVariable::HoldsNull() const {
    cell value = 0;
    if (!nullable_ || !GetFirstCell(value)) {
        return false;
    }
    if (value == null_value_) {
        return true;
    }
    if (type_ != OrmVariableType::Float) {
        return false;
    }
    float current = 0.0f;
    float null_float = 0.0f;
    std::memcpy(&current, &value, sizeof(float));
    std::memcpy(&null_float, &null_value_, sizeof(float));
    return current == null_float; // 0.0 and -0.0
}

bool OrmVariable::AppendLiteral(
    const std::shared_ptr<db::Handle>& handle,
    std::string& sql,
    std::uint32_t orm_id,
    std::string_view table_name) const {
    if (HoldsNull()) {
        sql.append("NULL");
        return true;
    }
    std::string value;
    if (!GetValueAsString(handle, value, orm_id, table_name)) {
        return false;
    }
    sql.push_back('\'');
    sql.append(value);
    sql.push_back('\'');
    return true;
}

bool OrmVariable::GetValueAsString(
    const std::shared_ptr<db::Handle>& handle,
    std::string& dest,
    std::uint32_t orm_id,
    std::string_view table_name) const {
    cell* ptr = ResolveAddr();
    if (!ptr) {
        return false;
    }

    switch (type_) {
        case OrmVariableType::Invalid:
            dest = "INVALID";
            return true;
        case OrmVariableType::Int:
            dest = std::to_string(static_cast<std::int32_t>(*ptr));
            return true;
        case OrmVariableType::Float: {
            float value = 0.0f;
            std::memcpy(&value, ptr, sizeof(float));
            if (!std::isfinite(value)) {
                Logger::Instance().Log(
                    LogLevel::Warning,
                    "ORM float variable linked with column '" + name_ +
                        "' is non-finite (NaN/Inf); substituting '0'" +
                        FormatOrmContext(orm_id, table_name));
                dest = "0";
                return true;
            }
            dest = numeric::FormatOrmFloat(value);
            return true;
        }
        case OrmVariableType::String: {
            std::string raw;
            if (!amx_str::ReadBounded(amx_, amx_addr_, var_maxlen_, raw)) {
                return false;
            }
            if (raw.empty()) {
                dest.clear();
                return true;
            }
            return handle && handle->EscapeString(raw, dest);
        }
    }
    return false;
}

void OrmVariable::SetValue(
    const char* value,
    std::uint32_t orm_id,
    std::string_view table_name,
    bool is_key) const {
    cell* ptr = ResolveAddr();
    if (!ptr) {
        Logger::Instance().Log(
            LogLevel::Warning,
            "variable linked with column '" + name_ + "' has invalid address or belongs to unloaded script" +
                FormatOrmContext(orm_id, table_name));
        return;
    }
    if (!value && nullable_ && !is_key) {
        *ptr = null_value_;
        return;
    }

    switch (type_) {
        case OrmVariableType::Invalid:
            break;
        case OrmVariableType::Int: {
            if (!value) {
                return;
            }
            std::int32_t parsed = 0;
            if (numeric::ParseInt(value, parsed)) {
                *ptr = static_cast<cell>(parsed);
            }
            break;
        }
        case OrmVariableType::Float: {
            if (!value) {
                return;
            }
            float parsed = 0.0f;
            if (numeric::ParseFloat(value, parsed)) {
                cell raw_cell = 0;
                std::memcpy(&raw_cell, &parsed, sizeof(float));
                *ptr = raw_cell;
            }
            break;
        }
        case OrmVariableType::String: {
            amx_str::WriteCString(amx_, amx_addr_, value ? value : "NULL", static_cast<cell>(var_maxlen_));
            break;
        }
    }
}

OrmInstance::OrmInstance(
    std::uint32_t id,
    std::uint32_t handle_id,
    std::string table,
    AMX* owner_amx,
    std::uint64_t owner_generation)
    : id_(id)
    , handle_id_(handle_id)
    , table_(std::move(table))
    , owner_amx_(owner_amx)
    , owner_generation_(owner_generation) {
}

bool OrmInstance::HasVariableName(std::string_view name) const {
    if (key_variable_.IsValid() && key_variable_.Name() == name) {
        return true;
    }
    for (const auto& v : variables_) {
        if (v.Name() == name) {
            return true;
        }
    }
    return false;
}

const OrmVariable* OrmInstance::FindVariableById(std::uint64_t id) const {
    if (key_variable_.IsValid() && key_variable_.Id() == id) {
        return &key_variable_;
    }
    for (const auto& v : variables_) {
        if (v.Id() == id) {
            return &v;
        }
    }
    return nullptr;
}

void OrmInstance::AppendVariableColumnList(std::string& sql) const {
    sql.push_back('`');
    for (std::size_t i = 0; i < variables_.size(); ++i) {
        if (i > 0) {
            sql.append("`,`");
        }
        sql.append(variables_[i].Name());
    }
    sql.push_back('`');
}

bool OrmInstance::AddVariable(
    AMX* amx,
    OrmVariableType type,
    std::string_view name,
    cell amx_addr,
    cell var_maxlen,
    std::string& out_err) {

    out_err.clear();
    if (type == OrmVariableType::Invalid) {
        out_err = "invalid variable type";
        return false;
    }
    if (name.empty()) {
        out_err = "empty variable name";
        return false;
    }
    if (!amx) {
        out_err = "invalid AMX instance";
        return false;
    }
    const std::uint64_t gen = ScriptRegistry::Instance().GetGeneration(amx);
    if (gen == 0) {
        out_err = "calling AMX is not a loaded script";
        return false;
    }
    if (amx_addr < 0 || amx->stp <= 0 ||
        static_cast<std::size_t>(amx_addr) >= static_cast<std::size_t>(amx->stp)) {
        out_err = "invalid variable PAWN address";
        return false;
    }
    cell* ptr = nullptr;
    if (amx_GetAddr(amx, amx_addr, &ptr) != AMX_ERR_NONE || !ptr) {
        out_err = "invalid variable PAWN address";
        return false;
    }
    if (type == OrmVariableType::String && var_maxlen <= 0) {
        out_err = "invalid maximal length for string type variable";
        return false;
    }
    if (HasVariableName(name)) {
        out_err = "variable is already registered";
        return false;
    }

    const std::size_t maxlen = (type == OrmVariableType::String)
        ? static_cast<std::size_t>(var_maxlen)
        : 0u;
    variables_.emplace_back(
        next_var_id_++,
        type,
        std::string(name),
        amx,
        gen,
        amx_addr,
        maxlen);
    return true;
}

bool OrmInstance::RemoveVariable(std::string_view name, std::string& out_err) {
    out_err.clear();
    if (name.empty()) {
        out_err = "empty column name";
        return false;
    }
    if (key_variable_.IsValid() && key_variable_.Name() == name) {
        key_variable_ = OrmVariable{};
        return true;
    }
    const auto it = std::find_if(variables_.begin(), variables_.end(),
        [name](const OrmVariable& v) { return v.Name() == name; });
    if (it == variables_.end()) {
        out_err = "variable not found";
        return false;
    }
    variables_.erase(it);
    return true;
}

void OrmInstance::ClearAllVariables() {
    for (const auto& v : variables_) {
        v.ClearFirstCell();
    }
    key_variable_.ClearFirstCell(true); // 0 makes orm_save insert
}

bool OrmInstance::SetKeyVariable(std::string_view name, std::string& out_err) {
    out_err.clear();
    if (name.empty()) {
        out_err = "empty column name";
        return false;
    }
    const auto it = std::find_if(variables_.begin(), variables_.end(),
        [name](const OrmVariable& v) { return v.Name() == name; });
    if (it == variables_.end()) {
        out_err = "variable not found";
        return false;
    }

    OrmVariable next_key = *it;
    variables_.erase(it);
    if (key_variable_.IsValid()) {
        variables_.push_back(std::move(key_variable_));
    }
    key_variable_ = std::move(next_key);
    return true;
}

bool OrmInstance::SetNullValue(std::string_view name, cell null_value, std::string& out_err) {
    out_err.clear();
    if (key_variable_.IsValid() && key_variable_.Name() == name) {
        out_err = "the key variable can't be NULL";
        return false;
    }
    const auto it = std::find_if(variables_.begin(), variables_.end(),
        [name](const OrmVariable& v) { return v.Name() == name; });
    if (it == variables_.end()) {
        out_err = "variable not found";
        return false;
    }
    it->SetNullValue(null_value);
    return true;
}

OrmQueryType OrmInstance::DetermineSaveQueryType() const {
    cell key_cell = 0;
    if (key_variable_.IsValid() && key_variable_.GetFirstCell(key_cell) && key_cell != 0) {
        return OrmQueryType::Update;
    }
    return OrmQueryType::Insert;
}

bool OrmInstance::GenerateQuery(
    OrmQueryType type,
    const std::shared_ptr<db::Handle>& handle,
    std::string& out_sql,
    std::vector<std::uint64_t>& out_bound_var_ids,
    std::string& out_err,
    const std::vector<std::string>* update_columns) const {

    out_sql.clear();
    out_bound_var_ids.clear();
    out_err.clear();

    if (type != OrmQueryType::Delete && variables_.empty()) {
        out_err = "no registered variables";
        return false;
    }
    if (!key_variable_.IsValid()) {
        out_err = "no key variable set";
        return false;
    }
    if (!handle) {
        out_err = "invalid connection handle";
        return false;
    }

    switch (type) {
        case OrmQueryType::Select: {
            std::string key_val;
            if (!key_variable_.GetValueAsString(handle, key_val, id_, table_)) {
                out_err = "can't represent variable value as string";
                return false;
            }
            out_bound_var_ids.reserve(variables_.size());
            for (const auto& v : variables_) {
                out_bound_var_ids.push_back(v.Id());
            }
            out_sql.reserve(64 + table_.size() + key_val.size() + variables_.size() * 16);
            out_sql.append("SELECT ");
            AppendVariableColumnList(out_sql);
            out_sql.append(" FROM `");
            out_sql.append(table_);
            out_sql.append("` WHERE `");
            out_sql.append(key_variable_.Name());
            out_sql.append("`='");
            out_sql.append(key_val);
            out_sql.append("' LIMIT 1");
            return true;
        }
        case OrmQueryType::Update: {
            if (update_columns) {
                for (const std::string& name : *update_columns) {
                    if (key_variable_.Name() == name) {
                        out_err = "the key variable '" + name + "' can't be updated";
                        return false;
                    }
                    if (!HasVariableName(name)) {
                        out_err = "no variable is linked to the column '" + name + "'";
                        return false;
                    }
                }
            }
            out_sql.reserve(64 + table_.size() + variables_.size() * 24);
            out_sql.append("UPDATE `");
            out_sql.append(table_);
            out_sql.append("` SET ");
            bool first = true;
            for (const auto& v : variables_) {
                if (update_columns &&
                    std::find(update_columns->begin(), update_columns->end(), v.Name()) == update_columns->end()) {
                    continue;
                }
                if (!first) {
                    out_sql.push_back(',');
                }
                first = false;
                out_sql.push_back('`');
                out_sql.append(v.Name());
                out_sql.append("`=");
                if (!v.AppendLiteral(handle, out_sql, id_, table_)) {
                    out_sql.clear();
                    out_err = "can't represent variable value as string";
                    return false;
                }
            }
            std::string val;
            if (!key_variable_.GetValueAsString(handle, val, id_, table_)) {
                out_sql.clear();
                out_err = "can't represent variable value as string";
                return false;
            }
            out_sql.append(" WHERE `");
            out_sql.append(key_variable_.Name());
            out_sql.append("`='");
            out_sql.append(val);
            out_sql.append("' LIMIT 1");
            return true;
        }
        case OrmQueryType::Insert: {
            out_sql.reserve(64 + table_.size() + variables_.size() * 24);
            out_sql.append("INSERT INTO `");
            out_sql.append(table_);
            out_sql.append("` (");
            AppendVariableColumnList(out_sql);
            out_sql.append(") VALUES (");
            for (std::size_t i = 0; i < variables_.size(); ++i) {
                if (i > 0) {
                    out_sql.push_back(',');
                }
                if (!variables_[i].AppendLiteral(handle, out_sql, id_, table_)) {
                    out_sql.clear();
                    out_err = "can't represent variable value as string";
                    return false;
                }
            }
            out_sql.push_back(')');
            return true;
        }
        case OrmQueryType::Delete: {
            std::string key_val;
            if (!key_variable_.GetValueAsString(handle, key_val, id_, table_)) {
                out_err = "can't represent variable value as string";
                return false;
            }
            out_sql.append("DELETE FROM `");
            out_sql.append(table_);
            out_sql.append("` WHERE `");
            out_sql.append(key_variable_.Name());
            out_sql.append("`='");
            out_sql.append(key_val);
            out_sql.append("' LIMIT 1");
            return true;
        }
        default:
            out_err = "invalid query type";
            return false;
    }
}

void OrmInstance::ApplySelectResult(
    const db::Result* result,
    const std::vector<std::uint64_t>& bound_var_ids,
    std::uint32_t row_idx) {

    if (destroyed_) {
        return;
    }
    if (!result || static_cast<std::uint64_t>(row_idx) >= result->RowCount()) {
        last_errno_ = OrmErrno::NoData;
        return;
    }

    for (std::size_t i = 0; i < bound_var_ids.size(); ++i) {
        const OrmVariable* var = FindVariableById(bound_var_ids[i]);
        if (!var) {
            continue;
        }
        const char* data = nullptr;
        if (result->GetValueByIndex(row_idx, static_cast<std::uint32_t>(i), data)) {
            var->SetValue(data, id_, table_);
        } else {
            Logger::Instance().Log(
                LogLevel::Warning,
                "no data to apply to variable linked with field '" + var->Name() + "'" +
                    FormatOrmContext(id_, table_));
        }
    }
    last_errno_ = OrmErrno::Ok;
}

bool OrmInstance::ApplyCacheResult(const db::Result* result, std::uint32_t row_idx) {
    if (destroyed_ || !result || static_cast<std::uint64_t>(row_idx) >= result->RowCount()) {
        return false;
    }

    auto apply_named = [&](const OrmVariable& var, const char* kind_label) {
        const char* data = nullptr;
        bool found = false;
        if (result->GetValueByName(row_idx, var.Name(), data, found)) {
            var.SetValue(data, id_, table_, &var == &key_variable_);
        } else {
            Logger::Instance().Log(
                LogLevel::Warning,
                std::string("no data to apply to ") + kind_label +
                    " linked with field '" + var.Name() + "'" +
                    FormatOrmContext(id_, table_));
        }
    };

    if (key_variable_.IsValid()) {
        apply_named(key_variable_, "key variable");
    }
    for (const auto& v : variables_) {
        apply_named(v, "variable");
    }
    return true;
}

bool OrmInstance::UpdateKeyValue(const db::Result* result) {
    if (destroyed_) {
        return false;
    }
    if (!result) {
        Logger::Instance().Log(LogLevel::Error, "no result" + FormatOrmContext(id_, table_));
        return false;
    }
    if (result->InsertId() == 0) {
        Logger::Instance().Log(LogLevel::Error, "inserted id is zero" + FormatOrmContext(id_, table_));
        return false;
    }
    if (!key_variable_.IsValid()) {
        Logger::Instance().Log(LogLevel::Error, "no key variable registered" + FormatOrmContext(id_, table_));
        return false;
    }
    if (cell* ptr = key_variable_.ResolveAddr()) {
        *ptr = static_cast<cell>(result->InsertId());
        return true;
    }
    Logger::Instance().Log(
        LogLevel::Warning,
        "key variable linked with column '" + key_variable_.Name() +
            "' has invalid address or belongs to unloaded script" +
            FormatOrmContext(id_, table_));
    return false;
}

bool OrmInstance::ShouldDestroyOnAmxUnload(AMX* unloaded_amx) const {
    if (!unloaded_amx) {
        return false;
    }
    const bool owner_loaded =
        (owner_amx_ != unloaded_amx) &&
        ScriptRegistry::Instance().IsValid(owner_amx_, owner_generation_);
    if (owner_loaded) {
        return false;
    }

    auto check_live = [&](const OrmVariable& v) -> bool {
        return v.IsValid() &&
               (v.Amx() != unloaded_amx) &&
               ScriptRegistry::Instance().IsValid(v.Amx(), v.Generation());
    };

    if (check_live(key_variable_)) {
        return false;
    }
    for (const auto& v : variables_) {
        if (check_live(v)) {
            return false;
        }
    }
    return true;
}

OrmManager& OrmManager::Instance() {
    static OrmManager instance;
    return instance;
}

std::uint32_t OrmManager::Create(
    AMX* amx,
    std::uint32_t handle_id,
    std::string table,
    std::string& out_err) {

    out_err.clear();
    if (handle_id == 0 || !db::HandleManager::Instance().Get(handle_id)) {
        out_err = "invalid connection handle";
        return 0;
    }
    if (table.empty()) {
        out_err = "empty table name";
        return 0;
    }
    const std::uint64_t owner_gen = amx ? ScriptRegistry::Instance().GetGeneration(amx) : 0u;
    const std::uint32_t id = pool_.Acquire();
    auto inst = std::make_shared<OrmInstance>(id, handle_id, std::move(table), amx, owner_gen);
    instances_.emplace(id, std::move(inst));
    return id;
}

std::shared_ptr<OrmInstance> OrmManager::Get(std::uint32_t id) const {
    if (id == 0) {
        return nullptr;
    }
    const auto it = instances_.find(id);
    return (it != instances_.end()) ? it->second : nullptr;
}

bool OrmManager::Destroy(std::uint32_t id) {
    const auto it = instances_.find(id);
    if (it == instances_.end()) {
        return false;
    }
    if (it->second) {
        it->second->MarkDestroyed();
    }
    instances_.erase(it);
    pool_.Release(id);
    return true;
}

void OrmManager::OnAmxUnload(AMX* amx) {
    if (!amx) {
        return;
    }
    std::vector<std::uint32_t> to_destroy;
    for (const auto& kv : instances_) {
        if (kv.second && kv.second->ShouldDestroyOnAmxUnload(amx)) {
            to_destroy.push_back(kv.first);
        }
    }
    for (std::uint32_t id : to_destroy) {
        Destroy(id);
    }
}

void OrmManager::Clear() {
    for (auto& kv : instances_) {
        if (kv.second) {
            kv.second->MarkDestroyed();
        }
    }
    instances_.clear();
    pool_.Reset();
}

} // namespace mysqlplus::orm
