#pragma once

#include "amx/AmxString.hpp"
#include "amx/DebugTrace.hpp"
#include "core/Logger.hpp"

#include <amx/amx.h>
#include <algorithm>
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>

namespace mysqlplus {

#if defined(_MSC_VER)
#define MYSQLPLUS_NOINLINE __declspec(noinline)
#else
#define MYSQLPLUS_NOINLINE __attribute__((noinline))
#endif

namespace detail {

// The error and debug paths stay out of line, so every native keeps only the checks on its fast path.
MYSQLPLUS_NOINLINE inline void LogNativeErrorNoThrow(AMX* amx, std::string_view name, const char* msg) noexcept {
    try {
        Logger::Instance().LogNative(LogLevel::Error, amx, name, msg ? msg : "unknown error");
    } catch (...) {
        // Last-resort swallow so no exception ever escapes a native boundary.
    }
}

MYSQLPLUS_NOINLINE inline void LogNativeDebugCallSlow(
    AMX* amx,
    std::string_view name,
    const cell* params,
    const char* sig) noexcept {
    try {
        const std::string_view mask(sig);
        const std::size_t argc = static_cast<std::size_t>(params[0]) / sizeof(cell);
        std::string msg(name);
        msg.push_back('(');
        const std::size_t n = std::min(argc, mask.size());
        for (std::size_t i = 0; i < n; ++i) {
            if (i > 0) {
                msg += ", ";
            }
            const cell raw = params[1 + i];
            switch (mask[i]) {
                case 's': {
                    std::string s;
                    if (amx_str::Read(amx, raw, s)) {
                        msg.push_back('"');
                        msg += s;
                        msg.push_back('"');
                    } else {
                        msg += "\"(invalid)\"";
                    }
                    break;
                }
                case '*':
                    msg += "\"*****\"";
                    break;
                case 'r': {
                    // Same as R41-4 (log-core): the host address of the reference, 8 upper-case hex digits.
                    cell* addr = nullptr;
                    if (amx_GetAddr(amx, raw, &addr) != AMX_ERR_NONE) {
                        addr = nullptr;
                    }
                    char buf[32]{};
                    std::snprintf(buf, sizeof(buf), "0x%08X",
                                  static_cast<unsigned int>(reinterpret_cast<std::uintptr_t>(addr)));
                    msg += buf;
                    break;
                }
                default:
                    msg += std::to_string(raw);
                    break;
            }
        }
        msg.push_back(')');

        if (debug_trace::IsEnabled()) {
            Logger::Instance().LogWithAmxTrace(LogLevel::Debug, amx, msg);
        } else {
            Logger::Instance().Log(LogLevel::Debug, msg);
        }
    } catch (...) {
        // Never allow debug logging failure to unwind across an AMX native boundary.
    }
}

inline void LogNativeDebugCall(
    AMX* amx,
    std::string_view name,
    const cell* params,
    const char* sig) noexcept {
    if (!sig || !Logger::Instance().IsEnabled(LogLevel::Debug) || !amx || !params || params[0] < 0) {
        return;
    }
    LogNativeDebugCallSlow(amx, name, params, sig);
}

MYSQLPLUS_NOINLINE inline void LogNativeArgcError(AMX* amx, std::string_view name, std::size_t min_params,
                                                  std::size_t argc) noexcept {
    char buf[128]{};
    std::snprintf(buf, sizeof(buf), "insufficient parameters (expected at least %u, got %u)",
                  static_cast<unsigned>(min_params), static_cast<unsigned>(argc));
    LogNativeErrorNoThrow(amx, name, buf);
}

MYSQLPLUS_NOINLINE inline void LogNativeInternalError(AMX* amx, std::string_view name, const char* what) noexcept {
    char buf[256]{};
    std::snprintf(buf, sizeof(buf), "internal error: %.220s", what ? what : "");
    LogNativeErrorNoThrow(amx, name, buf);
}

} // namespace detail

template <cell FailureRet, typename Fn>
cell GuardNative(
    AMX* amx,
    cell* params,
    std::string_view name,
    std::size_t min_params,
    Fn&& fn,
    const char* debug_sig = nullptr) noexcept {
    if (!amx || !params) {
        return FailureRet;
    }

    if (params[0] < 0) {
        detail::LogNativeErrorNoThrow(amx, name, "invalid parameter byte count");
        return FailureRet;
    }

    const std::size_t argc = static_cast<std::size_t>(params[0]) / sizeof(cell);
    if (argc < min_params) {
        detail::LogNativeArgcError(amx, name, min_params, argc);
        return FailureRet;
    }

    detail::LogNativeDebugCall(amx, name, params, debug_sig);

    try {
        return fn();
    } catch (const std::exception& ex) {
        detail::LogNativeInternalError(amx, name, ex.what());
        return FailureRet;
    } catch (...) {
        detail::LogNativeErrorNoThrow(amx, name, "internal unknown error");
        return FailureRet;
    }
}

} // namespace mysqlplus
