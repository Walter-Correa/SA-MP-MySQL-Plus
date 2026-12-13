#pragma once

#include <amx/amx.h>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace mysqlplus {

enum class CallbackError {
    None = 0,
    InvalidAmx,
    InvalidParameters,
    InvalidParamCount,
    InvalidFormatSpecifier,
    EmptyName,
    NotFound,
    ExpectedArraySize,
    InvalidArraySize,
    NoArraySize,
    InvalidReference
};

class Callback {
public:
    using ArrayArg = std::vector<cell>;
    struct CellArg {
        cell value = 0;
    };
    struct RefArg {
        cell amx_addr = 0;
    };
    using ArgVariant = std::variant<CellArg, std::string, ArrayArg, RefArg>;

    Callback(AMX* amx, std::uint64_t generation, int cb_index, std::string name, std::vector<ArgVariant> args);
    ~Callback() = default;

    Callback(const Callback&) = delete;
    Callback& operator=(const Callback&) = delete;

    static std::shared_ptr<Callback> Create(
        AMX* amx,
        std::string_view name,
        std::string_view format,
        const cell* params,
        std::size_t param_offset,
        CallbackError& out_err,
        std::string& out_err_msg,
        std::uint64_t known_generation = 0);

    // first_arg, when given, goes before the parameters of the format (mysql_transaction_commit).
    bool Execute(bool* out_push_failed = nullptr, const cell* first_arg = nullptr) const;

    AMX* Amx() const { return amx_; }
    std::uint64_t Generation() const { return generation_; }
    const std::string& Name() const { return name_; }

    // Tracks server-thread OnQueryError nesting depth across async error callbacks.
    static std::uint32_t ActiveErrorDepth();

private:
    AMX* amx_ = nullptr;
    std::uint64_t generation_ = 0;
    int cb_index_ = -1;
    std::string name_;
    std::vector<ArgVariant> args_;
};

// Executes Pawn's OnQueryError callback only on the originating script instance/generation,
// enforcing a strict recursion cap to break error loops.
void DispatchOnQueryError(
    AMX* amx,
    std::uint64_t generation,
    unsigned int error_id,
    std::string_view error_msg,
    std::string_view callback_name,
    std::string_view query,
    std::uint32_t handle_id,
    std::uint32_t parent_error_depth);

} // namespace mysqlplus
