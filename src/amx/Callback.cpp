#include "amx/Callback.hpp"

#include "amx/AmxString.hpp"
#include "amx/ScriptRegistry.hpp"
#include "core/Logger.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace mysqlplus {

namespace {

thread_local std::uint32_t g_active_error_depth = 0;
constexpr std::uint32_t kMaxErrorRecursionDepth = 5;

struct ScopedErrorDepth {
    std::uint32_t prev = 0;
    explicit ScopedErrorDepth(std::uint32_t next) noexcept : prev(g_active_error_depth) {
        g_active_error_depth = next;
    }
    ~ScopedErrorDepth() {
        g_active_error_depth = prev;
    }
    ScopedErrorDepth(const ScopedErrorDepth&) = delete;
    ScopedErrorDepth& operator=(const ScopedErrorDepth&) = delete;
};

} // namespace

Callback::Callback(
    AMX* amx,
    std::uint64_t generation,
    int cb_index,
    std::string name,
    std::vector<ArgVariant> args)
    : amx_(amx),
      generation_(generation),
      cb_index_(cb_index),
      name_(std::move(name)),
      args_(std::move(args)) {}

std::uint32_t Callback::ActiveErrorDepth() {
    return g_active_error_depth;
}

std::shared_ptr<Callback> Callback::Create(
    AMX* amx,
    std::string_view name,
    std::string_view format,
    const cell* params,
    std::size_t param_offset,
    CallbackError& out_err,
    std::string& out_err_msg,
    std::uint64_t known_generation) {
    out_err = CallbackError::None;
    out_err_msg.clear();

    if (!amx) {
        out_err = CallbackError::InvalidAmx;
        out_err_msg = "invalid AMX";
        return nullptr;
    }

    const std::uint64_t generation =
        (known_generation != 0) ? known_generation : ScriptRegistry::Instance().GetGeneration(amx);
    if (generation == 0) {
        out_err = CallbackError::InvalidAmx;
        out_err_msg = "unregistered or invalid AMX instance";
        return nullptr;
    }

    if (!params || param_offset == 0 || params[0] < 0) {
        out_err = CallbackError::InvalidParameters;
        out_err_msg = "invalid parameters";
        return nullptr;
    }

    if (name.empty()) {
        out_err = CallbackError::EmptyName;
        out_err_msg = "empty name specified";
        return nullptr;
    }

    std::string cb_name(name);
    int cb_idx = -1;
    if (amx_FindPublic(amx, cb_name.c_str(), &cb_idx) != AMX_ERR_NONE || cb_idx < 0) {
        out_err = CallbackError::NotFound;
        out_err_msg = "callback \"" + cb_name + "\" does not exist";
        return nullptr;
    }

    const std::size_t total_argc = static_cast<std::size_t>(params[0]) / sizeof(cell);
    const std::size_t fixed_before = param_offset - 1;
    if (total_argc < fixed_before || (total_argc - fixed_before) != format.size()) {
        out_err = CallbackError::InvalidParamCount;
        out_err_msg = "parameter count does not match format specifier length";
        return nullptr;
    }

    std::vector<ArgVariant> args;
    args.reserve(format.size());

    bool has_pending_array = false;
    cell pending_array_amx_addr = 0;

    for (std::size_t i = 0; i < format.size(); ++i) {
        const char spec = format[i];
        const cell raw_param = params[param_offset + i];

        if (has_pending_array && spec != 'd' && spec != 'i') {
            out_err = CallbackError::ExpectedArraySize;
            out_err_msg = std::string("expected 'd'/'i' specifier for array size (got '") + spec + "' instead)";
            return nullptr;
        }

        switch (spec) {
            case 'd':
            case 'i': {
                cell* addr = nullptr;
                if (amx_GetAddr(amx, raw_param, &addr) != AMX_ERR_NONE || !addr) {
                    out_err = CallbackError::InvalidReference;
                    out_err_msg = "invalid reference passed";
                    return nullptr;
                }
                const cell value = *addr;

                if (has_pending_array) {
                    if (value <= 0) {
                        out_err = CallbackError::InvalidArraySize;
                        out_err_msg = "invalid array size '" + std::to_string(value) + "'";
                        return nullptr;
                    }
                    const std::uint64_t byte_span = static_cast<std::uint64_t>(value) * sizeof(cell);
                    const std::uint64_t end_addr =
                        static_cast<std::uint64_t>(static_cast<ucell>(pending_array_amx_addr)) + byte_span;
                    if (pending_array_amx_addr < 0 ||
                        end_addr < static_cast<std::uint64_t>(static_cast<ucell>(pending_array_amx_addr)) ||
                        end_addr > static_cast<std::uint64_t>(static_cast<ucell>(amx->stp))) {
                        out_err = CallbackError::InvalidArraySize;
                        out_err_msg = "invalid array size '" + std::to_string(value) + "'";
                        return nullptr;
                    }

                    cell* arr_ptr = nullptr;
                    if (amx_GetAddr(amx, pending_array_amx_addr, &arr_ptr) != AMX_ERR_NONE || !arr_ptr) {
                        out_err = CallbackError::InvalidReference;
                        out_err_msg = "invalid array reference passed";
                        return nullptr;
                    }

                    ArrayArg copied(arr_ptr, arr_ptr + static_cast<std::size_t>(value));
                    args.emplace_back(std::move(copied));
                    has_pending_array = false;
                }

                args.emplace_back(CellArg{value});
                break;
            }
            case 'f':
            case 'b': {
                cell* addr = nullptr;
                if (amx_GetAddr(amx, raw_param, &addr) != AMX_ERR_NONE || !addr) {
                    out_err = CallbackError::InvalidReference;
                    out_err_msg = "invalid reference passed";
                    return nullptr;
                }
                args.emplace_back(CellArg{*addr});
                break;
            }
            case 's': {
                std::string str;
                if (!amx_str::Read(amx, raw_param, str)) {
                    out_err = CallbackError::InvalidReference;
                    out_err_msg = "invalid string reference passed";
                    return nullptr;
                }
                args.emplace_back(std::move(str));
                break;
            }
            case 'a':
                has_pending_array = true;
                pending_array_amx_addr = raw_param;
                break;
            case 'r': {
                cell* addr = nullptr;
                if (amx_GetAddr(amx, raw_param, &addr) != AMX_ERR_NONE || !addr) {
                    out_err = CallbackError::InvalidReference;
                    out_err_msg = "invalid reference passed";
                    return nullptr;
                }
                args.emplace_back(RefArg{raw_param});
                break;
            }
            default:
                out_err = CallbackError::InvalidFormatSpecifier;
                out_err_msg = std::string("invalid format specifier '") + spec + "'";
                return nullptr;
        }
    }

    if (has_pending_array) {
        out_err = CallbackError::NoArraySize;
        out_err_msg = "no array size specified after 'a' specifier";
        return nullptr;
    }

    if (Logger::Instance().IsEnabled(LogLevel::Info)) {
        Logger::Instance().Log(
            LogLevel::Info,
            "Callback '" + cb_name + "' set up for delayed execution.");
    }

    return std::make_shared<Callback>(amx, generation, cb_idx, std::move(cb_name), std::move(args));
}

bool Callback::Execute(bool* out_push_failed, const cell* first_arg) const {
    if (out_push_failed) {
        *out_push_failed = false;
    }
    if (!ScriptRegistry::Instance().IsValid(amx_, generation_)) {
        if (Logger::Instance().IsEnabled(LogLevel::Info)) {
            Logger::Instance().Log(
                LogLevel::Info,
                "Discarding callback '" + name_ + "' because its script is no longer loaded.");
        }
        return false;
    }

    if (Logger::Instance().IsEnabled(LogLevel::Info)) {
        Logger::Instance().Log(
            LogLevel::Info,
            "Executing callback '" + name_ + "' with " +
                std::to_string(args_.size()) +
                (args_.size() == 1 ? " parameter..." : " parameters..."));
    }

    const cell saved_hea = amx_->hea;
    const cell saved_stk = amx_->stk;
    const int saved_paramcount = amx_->paramcount;

    auto restore_stack_heap = [&]() {
        amx_->hea = saved_hea;
        amx_->stk = saved_stk;
        amx_->paramcount = saved_paramcount;
    };

    cell first_heap_addr = -1;
    bool push_ok = true;

    // Push arguments in reverse order to match Pawn's right-to-left stack convention.
    for (auto it = args_.rbegin(); it != args_.rend(); ++it) {
        int err = AMX_ERR_NONE;
        if (const auto* cell_arg = std::get_if<CellArg>(&*it)) {
            err = amx_Push(amx_, cell_arg->value);
        } else if (const auto* str_arg = std::get_if<std::string>(&*it)) {
            cell tmp_addr = 0;
            err = amx_PushString(amx_, &tmp_addr, nullptr, str_arg->c_str(), 0, 0);
            if (err == AMX_ERR_NONE && first_heap_addr < 0) {
                first_heap_addr = tmp_addr;
            }
        } else if (const auto* arr_arg = std::get_if<ArrayArg>(&*it)) {
            cell tmp_addr = 0;
            err = amx_PushArray(
                amx_,
                &tmp_addr,
                nullptr,
                const_cast<cell*>(arr_arg->data()),
                static_cast<int>(arr_arg->size()));
            if (err == AMX_ERR_NONE && first_heap_addr < 0) {
                first_heap_addr = tmp_addr;
            }
        } else if (const auto* ref_arg = std::get_if<RefArg>(&*it)) {
            cell* ptr = nullptr;
            err = amx_GetAddr(amx_, ref_arg->amx_addr, &ptr);
            if (err == AMX_ERR_NONE && ptr) {
                err = amx_Push(amx_, ref_arg->amx_addr);
            } else if (err == AMX_ERR_NONE) {
                err = AMX_ERR_MEMACCESS;
            }
        }

        if (err != AMX_ERR_NONE) {
            restore_stack_heap();
            Logger::Instance().Log(
                LogLevel::Error,
                "failed to push parameter for callback '" + name_ + "' (AMX error " +
                    std::to_string(err) + ")");
            push_ok = false;
            break;
        }
    }

    if (push_ok && first_arg && amx_Push(amx_, *first_arg) != AMX_ERR_NONE) {
        restore_stack_heap();
        Logger::Instance().Log(LogLevel::Error, "failed to push parameter for callback '" + name_ + "'");
        push_ok = false;
    }

    if (!push_ok) {
        if (out_push_failed) {
            *out_push_failed = true;
        }
        return false;
    }

    cell retval = 0;
    const int exec_err = amx_Exec(amx_, &retval, cb_index_);

    if (first_heap_addr >= 0) {
        amx_Release(amx_, first_heap_addr);
    }

    if (exec_err != AMX_ERR_NONE && exec_err != AMX_ERR_SLEEP) {
        char buf[256]{};
        std::snprintf(
            buf,
            sizeof(buf),
            "callback '%.128s' failed during execution (AMX error %d)",
            name_.c_str(),
            exec_err);
        Logger::Instance().Log(LogLevel::Error, buf);
        return false;
    }

    if (Logger::Instance().IsEnabled(LogLevel::Info)) {
        Logger::Instance().Log(LogLevel::Info, "Callback successfully executed.");
    }
    return true;
}

void DispatchOnQueryError(
    AMX* amx,
    std::uint64_t generation,
    unsigned int error_id,
    std::string_view error_msg,
    std::string_view callback_name,
    std::string_view query,
    std::uint32_t handle_id,
    std::uint32_t parent_error_depth) {
    if (!amx || !ScriptRegistry::Instance().IsValid(amx, generation)) {
        return;
    }

    const std::uint32_t next_depth = parent_error_depth + 1;
    if (next_depth >= kMaxErrorRecursionDepth) {
        Logger::Instance().Log(
            LogLevel::Error,
            "OnQueryError recursion limit (5) reached; stopping error callback chain.");
        return;
    }

    int cb_idx = -1;
    if (amx_FindPublic(amx, "OnQueryError", &cb_idx) != AMX_ERR_NONE || cb_idx < 0) {
        return;
    }

    // forward OnQueryError(errorid, const error[], const callback[], const query[], MySQL:handle);
    auto try_dispatch = [&](std::string_view dispatched_query, bool& out_push_failed) {
        std::vector<Callback::ArgVariant> args;
        args.reserve(5);
        args.emplace_back(Callback::CellArg{static_cast<cell>(error_id)});
        args.emplace_back(std::string(error_msg));
        args.emplace_back(std::string(callback_name));
        args.emplace_back(std::string(dispatched_query));
        args.emplace_back(Callback::CellArg{static_cast<cell>(handle_id)});

        Callback err_cb(amx, generation, cb_idx, "OnQueryError", std::move(args));
        ScopedErrorDepth depth_guard(next_depth);
        err_cb.Execute(&out_push_failed);
    };

    bool push_failed = false;
    try_dispatch(query, push_failed);
    if (push_failed && query.size() > 1024u) {
        push_failed = false;
        try_dispatch(query.substr(0, 1024u), push_failed);
    }
    if (push_failed && !query.empty()) {
        push_failed = false;
        try_dispatch({}, push_failed);
    }
}

} // namespace mysqlplus
