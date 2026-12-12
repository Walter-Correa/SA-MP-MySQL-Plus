#include "core/SqlFormatter.hpp"

#include "core/Numeric.hpp"

#include <fmt/printf.h>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <exception>

namespace mysqlplus {

namespace {

bool IsAsciiAlpha(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool IsFlagChar(unsigned char c) {
    return c == '-' || c == '+' || c == ' ' || c == '#' || c == '0';
}

} // namespace

SqlFormatResult FormatSql(
    std::string_view format,
    std::int32_t max_dest_cells,
    const SqlArgSource& args,
    const std::function<bool(std::string_view, std::string&)>& escape_fn) {
    SqlFormatResult res;

    if (max_dest_cells <= 0) {
        res.error = "invalid destination size (" + std::to_string(max_dest_cells) + ")";
        return res;
    }

    const std::size_t max_chars = static_cast<std::size_t>(max_dest_cells) - 1;
    std::string buf;
    buf.reserve(std::min<std::size_t>(max_chars, format.size() * 2u + 64u));
    std::string scratch_arg;
    std::string scratch_escaped;

    const std::int32_t arg_count = args.Count();
    std::int32_t arg_idx = 0;

    for (std::size_t i = 0; i < format.size(); ++i) {
        const std::size_t pct = format.find('%', i);
        if (pct != i) {
            const std::size_t chunk_end = (pct == std::string_view::npos) ? format.size() : pct;
            const std::size_t chunk_len = chunk_end - i;
            if (chunk_len > max_chars - buf.size()) {
                res.error = "destination size '" + std::to_string(max_dest_cells) + "' is too small";
                return res;
            }
            buf.append(format.data() + i, chunk_len);
            if (pct == std::string_view::npos) {
                break;
            }
            i = pct;
        }

        if (i + 1 >= format.size()) {
            res.error = "trailing '%' in format string";
            return res;
        }

        if (format[i + 1] == '%') {
            if (buf.size() >= max_chars) {
                res.error = "destination size '" + std::to_string(max_dest_cells) + "' is too small";
                return res;
            }
            buf.push_back('%');
            ++i;
            continue;
        }

        const std::size_t spec_start = i;
        std::size_t j = i + 1;

        while (j < format.size() && IsFlagChar(static_cast<unsigned char>(format[j]))) {
            ++j;
        }

        std::size_t width_val = 0;
        while (j < format.size() && format[j] >= '0' && format[j] <= '9') {
            width_val = width_val * 10 + static_cast<std::size_t>(format[j] - '0');
            if (width_val > max_chars && width_val > 4096) {
                res.error = "format width exceeds maximum allowed";
                return res;
            }
            ++j;
        }

        if (j < format.size() && format[j] == '.') {
            ++j;
            std::size_t prec_val = 0;
            while (j < format.size() && format[j] >= '0' && format[j] <= '9') {
                prec_val = prec_val * 10 + static_cast<std::size_t>(format[j] - '0');
                if (prec_val > 4096) {
                    res.error = "format precision exceeds maximum allowed";
                    return res;
                }
                ++j;
            }
        }

        if (j >= format.size()) {
            res.error = "incomplete format specifier";
            return res;
        }

        const unsigned char spec_ch = static_cast<unsigned char>(format[j]);
        if (!IsAsciiAlpha(spec_ch)) {
            res.error = "invalid format specifier";
            return res;
        }

        if (arg_idx >= arg_count) {
            res.error = "no value for specifier '%" + std::string(1, static_cast<char>(spec_ch)) + "' passed";
            return res;
        }

        const bool plain_spec = (j == spec_start + 1);
        const std::string_view spec_sv = format.substr(spec_start, j - spec_start + 1);

        try {
            switch (spec_ch) {
                case 'd':
                case 'i': {
                    std::int32_t v = 0;
                    if (!args.GetInt(arg_idx, v)) {
                        res.error = "failed to read integer argument";
                        return res;
                    }
                    if (plain_spec) {
                        char num_buf[24];
                        const auto tc = std::to_chars(num_buf, num_buf + sizeof(num_buf), static_cast<int>(v));
                        buf.append(num_buf, static_cast<std::size_t>(tc.ptr - num_buf));
                    } else {
                        buf.append(fmt::sprintf(spec_sv, static_cast<int>(v)));
                    }
                    break;
                }
                case 'o':
                case 'x':
                case 'X':
                case 'u': {
                    std::int32_t v = 0;
                    if (!args.GetInt(arg_idx, v)) {
                        res.error = "failed to read integer argument";
                        return res;
                    }
                    if (plain_spec && spec_ch == 'u') {
                        char num_buf[24];
                        const auto tc = std::to_chars(
                            num_buf, num_buf + sizeof(num_buf), static_cast<unsigned int>(v));
                        buf.append(num_buf, static_cast<std::size_t>(tc.ptr - num_buf));
                    } else {
                        buf.append(fmt::sprintf(spec_sv, static_cast<unsigned int>(v)));
                    }
                    break;
                }
                case 'f':
                case 'F':
                case 'a':
                case 'A':
                case 'g':
                case 'G': {
                    float f = 0.0f;
                    if (!args.GetFloat(arg_idx, f)) {
                        res.error = "failed to read float argument";
                        return res;
                    }
                    buf.append(fmt::sprintf(spec_sv, static_cast<double>(f)));
                    break;
                }
                case 's': {
                    scratch_arg.clear();
                    if (!args.GetString(arg_idx, scratch_arg)) {
                        res.error = "failed to read string argument";
                        return res;
                    }
                    buf.append(scratch_arg);
                    break;
                }
                case 'e': {
                    scratch_arg.clear();
                    if (!args.GetString(arg_idx, scratch_arg)) {
                        res.error = "failed to read string argument";
                        return res;
                    }
                    if (!scratch_arg.empty()) {
                        if (!escape_fn) {
                            res.error = "no escape function available";
                            return res;
                        }
                        scratch_escaped.clear();
                        if (!escape_fn(scratch_arg, scratch_escaped)) {
                            res.error = "can't escape string";
                            return res;
                        }
                        buf.append(scratch_escaped);
                    }
                    break;
                }
                case 'b': {
                    std::int32_t v = 0;
                    if (!args.GetInt(arg_idx, v)) {
                        res.error = "failed to read integer argument";
                        return res;
                    }
                    buf.append(numeric::FormatIntBinary(v));
                    break;
                }
                default:
                    res.error = "invalid format specifier '%" + std::string(1, static_cast<char>(spec_ch)) + "'";
                    return res;
            }
        } catch (const std::exception& ex) {
            res.error = std::string("format error: ") + ex.what();
            return res;
        }

        if (buf.size() > max_chars) {
            res.error = "destination size '" + std::to_string(max_dest_cells) + "' is too small";
            return res;
        }

        ++arg_idx;
        i = j;
    }

    res.ok = true;
    res.output = std::move(buf);
    return res;
}

} // namespace mysqlplus
