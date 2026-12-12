#include "core/Numeric.hpp"

#include <fmt/format.h>

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <locale.h>

#ifdef _WIN32
#include <clocale>
#endif

namespace mysqlplus::numeric {

namespace {

bool AsciiEqNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) {
            return false;
        }
    }
    return true;
}

float ParseFloatCLocale(const char* token) {
#ifdef _WIN32
    static const _locale_t c_loc = _create_locale(LC_NUMERIC, "C");
    char* end_ptr = nullptr;
    return _strtof_l(token, &end_ptr, c_loc);
#else
    static const locale_t c_loc = ::newlocale(LC_NUMERIC_MASK, "C", nullptr);
    char* end_ptr = nullptr;
    return ::strtof_l(token, &end_ptr, c_loc);
#endif
}

} // namespace

bool ParseInt(std::string_view src, std::int32_t& dest) {
    if (src.empty()) {
        return false;
    }

    std::size_t i = 0;
    bool negative = false;
    if (src[i] == '-') {
        negative = true;
        ++i;
    } else if (src[i] == '+') {
        ++i;
    }

    if (i >= src.size()) {
        return false;
    }
    const unsigned char first = static_cast<unsigned char>(src[i]);
    if (first < '0' || first > '9') {
        return false;
    }

    const std::uint64_t limit = negative
        ? static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) + 1ULL
        : static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());

    std::uint64_t acc = 0;
    for (; i < src.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(src[i]);
        if (ch < '0' || ch > '9') {
            break;
        }
        const std::uint64_t digit = static_cast<std::uint64_t>(ch - '0');
        if (acc > (limit - digit) / 10ULL) {
            return false;
        }
        acc = acc * 10ULL + digit;
    }

    if (negative) {
        if (acc == 0) {
            dest = 0;
        } else if (acc == limit) {
            dest = std::numeric_limits<std::int32_t>::min();
        } else {
            dest = -static_cast<std::int32_t>(acc);
        }
    } else {
        dest = static_cast<std::int32_t>(acc);
    }
    return true;
}

bool ParseFloat(std::string_view src, float& dest) {
    if (src.empty()) {
        return false;
    }

    std::size_t i = 0;
    bool negative = false;
    if (src[i] == '-') {
        negative = true;
        ++i;
    } else if (src[i] == '+') {
        ++i;
    }

    if (i >= src.size()) {
        return false;
    }

    // Check inf / infinity / nan (case-insensitive)
    const std::string_view rest = src.substr(i);
    if (rest.size() >= 3 && AsciiEqNoCase(rest.substr(0, 3), "inf")) {
        dest = negative
            ? -std::numeric_limits<float>::infinity()
            : std::numeric_limits<float>::infinity();
        return true;
    }
    if (rest.size() >= 3 && AsciiEqNoCase(rest.substr(0, 3), "nan")) {
        const float qnan = std::numeric_limits<float>::quiet_NaN();
        dest = negative ? -qnan : qnan;
        return true;
    }

    // Parse mantissa: (\d+(\.\d*)?|\.\d+)
    bool has_digits = false;
    while (i < src.size() && src[i] >= '0' && src[i] <= '9') {
        has_digits = true;
        ++i;
    }
    if (i < src.size() && src[i] == '.') {
        ++i;
        while (i < src.size() && src[i] >= '0' && src[i] <= '9') {
            has_digits = true;
            ++i;
        }
    }
    if (!has_digits) {
        return false;
    }

    // Optional exponent: [eE][+-]?\d+ (only consume if at least 1 digit follows)
    if (i < src.size() && (src[i] == 'e' || src[i] == 'E')) {
        std::size_t exp_pos = i + 1;
        if (exp_pos < src.size() && (src[exp_pos] == '+' || src[exp_pos] == '-')) {
            ++exp_pos;
        }
        if (exp_pos < src.size() && src[exp_pos] >= '0' && src[exp_pos] <= '9') {
            i = exp_pos;
            while (i < src.size() && src[i] >= '0' && src[i] <= '9') {
                ++i;
            }
        }
    }

    const std::string_view token = src.substr(0, i);
    char stack_buf[128];
    std::string heap_buf;
    const char* cstr = nullptr;
    if (token.size() < sizeof(stack_buf)) {
        std::memcpy(stack_buf, token.data(), token.size());
        stack_buf[token.size()] = '\0';
        cstr = stack_buf;
    } else {
        heap_buf.assign(token);
        cstr = heap_buf.c_str();
    }

    dest = ParseFloatCLocale(cstr);
    return true;
}

std::string FormatIntBinary(std::int32_t value) {
    if (value == 0) {
        return "0";
    }
    const bool negative = value < 0;
    std::uint32_t mag = negative
        ? (0u - static_cast<std::uint32_t>(value))
        : static_cast<std::uint32_t>(value);

    char buf[34];
    std::size_t pos = sizeof(buf);
    while (mag != 0) {
        buf[--pos] = static_cast<char>('0' + (mag & 1u));
        mag >>= 1u;
    }
    if (negative) {
        buf[--pos] = '-';
    }
    return std::string(buf + pos, sizeof(buf) - pos);
}

std::string FormatOrmFloat(float value) {
    if (!std::isfinite(value)) {
        return "0";
    }
    return fmt::format("{}", value);
}

} // namespace mysqlplus::numeric
