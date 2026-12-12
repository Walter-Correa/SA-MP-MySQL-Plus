#include "amx/AmxString.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace mysqlplus::amx_str {

namespace {

bool ComputeRemainingCells(AMX* amx, cell amx_addr, std::size_t& out_cells) {
    out_cells = 0;
    if (!amx || amx_addr < 0 || amx->stp <= 0) {
        return false;
    }
    const std::size_t byte_offset = static_cast<std::size_t>(amx_addr);
    const std::size_t stp = static_cast<std::size_t>(amx->stp);
    if (byte_offset >= stp) {
        return false;
    }
    out_cells = (stp - byte_offset) / sizeof(cell);
    return out_cells > 0;
}

bool ReadImpl(AMX* amx, cell amx_addr, std::size_t max_len, bool bounded, std::string& out) {
    out.clear();
    std::size_t max_cells = 0;
    if (!ComputeRemainingCells(amx, amx_addr, max_cells)) {
        return false;
    }
    if (bounded) {
        if (max_len == 0) {
            return false;
        }
        max_cells = std::min(max_cells, max_len);
    }

    cell* phys = nullptr;
    if (amx_GetAddr(amx, amx_addr, &phys) != AMX_ERR_NONE || !phys) {
        return false;
    }

    // Pawn uses signed comparison against UNPACKEDMAX to distinguish packed strings.
    const bool packed = (*phys > UNPACKEDMAX);
    std::size_t len = 0;
    bool found_nul = false;

    if (packed) {
        for (std::size_t c = 0; c < max_cells && !found_nul; ++c) {
            const ucell word = static_cast<ucell>(phys[c]);
            for (int shift = static_cast<int>(sizeof(cell) - 1) * 8; shift >= 0; shift -= 8) {
                const unsigned char ch = static_cast<unsigned char>((word >> shift) & 0xFFu);
                if (ch == '\0') {
                    found_nul = true;
                    break;
                }
                ++len;
            }
        }
    } else {
        for (std::size_t c = 0; c < max_cells; ++c) {
            if (phys[c] == 0) {
                found_nul = true;
                break;
            }
            ++len;
        }
    }

    if (!found_nul) {
        if (!bounded) {
            return false;
        }
        // Clamp an unterminated Pawn array cleanly to max_cells capacity.
        len = packed ? (max_cells * sizeof(cell) - 1u) : (max_cells - 1u);
    }
    if (len == 0) {
        return true;
    }

    out.resize(len);
    if (amx_GetString(out.data(), phys, 0, len + 1) != AMX_ERR_NONE) {
        out.clear();
        return false;
    }
    return true;
}

bool ResolveDestCells(AMX* amx, cell amx_addr, cell max_len, cell*& out_phys, std::size_t& out_limit) {
    if (!amx || max_len <= 0) {
        return false;
    }
    std::size_t avail_cells = 0;
    if (!ComputeRemainingCells(amx, amx_addr, avail_cells)) {
        return false;
    }
    if (amx_GetAddr(amx, amx_addr, &out_phys) != AMX_ERR_NONE || !out_phys) {
        return false;
    }
    out_limit = std::min(static_cast<std::size_t>(max_len), avail_cells);
    return true;
}

bool WriteTruncated(cell* phys, std::size_t limit, const char* data, std::size_t len) {
    const std::size_t max_chars = limit - 1;
    const std::size_t copy_len = std::min(len, max_chars);

    char stack_buf[512];
    if (copy_len < sizeof(stack_buf)) {
        if (copy_len > 0) {
            std::memcpy(stack_buf, data, copy_len);
        }
        stack_buf[copy_len] = '\0';
        // Delegate cell encoding to amx_SetString so byte values >= 0x80 match SA-MP/AMX cell layout.
        return amx_SetString(phys, stack_buf, 0, 0, limit) == AMX_ERR_NONE;
    }

    std::string truncated(data, copy_len);
    // Delegate cell encoding to amx_SetString so byte values >= 0x80 match SA-MP/AMX cell layout.
    return amx_SetString(phys, truncated.c_str(), 0, 0, limit) == AMX_ERR_NONE;
}

} // namespace

bool Read(AMX* amx, cell amx_addr, std::string& out) {
    return ReadImpl(amx, amx_addr, 0, false, out);
}

bool ReadBounded(AMX* amx, cell amx_addr, std::size_t max_cells, std::string& out) {
    return ReadImpl(amx, amx_addr, max_cells, true, out);
}

bool Write(AMX* amx, cell amx_addr, std::string_view value, cell max_len) {
    cell* phys = nullptr;
    std::size_t limit = 0;
    if (!ResolveDestCells(amx, amx_addr, max_len, phys, limit)) {
        return false;
    }
    return WriteTruncated(phys, limit, value.data(), value.size());
}

bool WriteCString(AMX* amx, cell amx_addr, const char* value, cell max_len) {
    if (!value) {
        return false;
    }
    cell* phys = nullptr;
    std::size_t limit = 0;
    if (!ResolveDestCells(amx, amx_addr, max_len, phys, limit)) {
        return false;
    }
    if (std::memchr(value, '\0', limit) != nullptr) {
        // Delegate cell encoding directly when source already ends within limit - 1 bytes.
        return amx_SetString(phys, value, 0, 0, limit) == AMX_ERR_NONE;
    }
    return WriteTruncated(phys, limit, value, limit - 1);
}

} // namespace mysqlplus::amx_str
