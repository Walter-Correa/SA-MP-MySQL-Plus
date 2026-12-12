#include "amx/DebugTrace.hpp"

#include "amx/ScriptRegistry.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <mutex>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace mysqlplus::debug_trace {

namespace {

std::atomic<bool> g_enabled{true};
std::mutex g_search_mutex;
std::vector<std::string> g_search_paths{"gamemodes", "filterscripts"};

constexpr std::uint16_t kAmxDbgMagic = 0xF1EFu;
constexpr std::size_t kMaxFrames = 32;
constexpr std::size_t kMaxHeaderPrefixBytes = 16u * 1024u * 1024u;
constexpr std::size_t kMaxDebugChunkBytes = 64u * 1024u * 1024u;
constexpr std::size_t kUint16WrapStep = 65536u;

#pragma pack(push, 1)
struct AmxDbgHdr {
    std::uint32_t size;
    std::uint16_t magic;
    std::int8_t file_version;
    std::int8_t amx_version;
    std::uint16_t flags;
    std::uint16_t files;
    std::uint16_t lines;
    std::uint16_t symbols;
    std::uint16_t tags;
    std::uint16_t automatons;
    std::uint16_t states;
};

struct AmxDbgLine {
    ucell address;
    std::int32_t line;
};

struct AmxDbgSymMin {
    ucell address;
    std::uint16_t tag;
    ucell codestart;
    ucell codeend;
    std::int8_t ident;
    std::int8_t vclass;
    std::uint16_t dim;
    char name0;
};

struct AmxDbgTagMin {
    std::uint16_t tag;
    char name0;
};

struct AmxDbgMachineMin {
    std::uint16_t automaton;
    ucell address;
    char name0;
};

struct AmxDbgStateMin {
    std::uint16_t state;
    std::uint16_t automaton;
    char name0;
};
#pragma pack(pop)

static_assert(sizeof(AmxDbgHdr) == 22, "Unexpected AmxDbgHdr size");
static_assert(sizeof(AmxDbgLine) == 8, "Unexpected AmxDbgLine size");

std::filesystem::path PathFromUtf8(std::string_view utf8_path) {
#ifdef _WIN32
    if (utf8_path.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8_path.data(), static_cast<int>(utf8_path.size()), nullptr, 0);
    if (needed <= 0) {
        return std::filesystem::path(std::string(utf8_path));
    }
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8_path.data(), static_cast<int>(utf8_path.size()), wide.data(), needed);
    return std::filesystem::path(std::move(wide));
#else
    return std::filesystem::path(std::string(utf8_path));
#endif
}

std::FILE* OpenBinaryRead(const std::filesystem::path& path) {
#ifdef _WIN32
    return _wfopen(path.c_str(), L"rb");
#else
    return std::fopen(path.c_str(), "rb");
#endif
}

bool HasAmxExtension(const std::filesystem::path& p) {
    const std::string ext = p.extension().string();
    if (ext.size() != 4) {
        return false;
    }
    return ext[0] == '.' &&
           (ext[1] == 'a' || ext[1] == 'A') &&
           (ext[2] == 'm' || ext[2] == 'M') &&
           (ext[3] == 'x' || ext[3] == 'X');
}

std::uint64_t HashBytesFNV1a(const std::uint8_t* data, std::size_t len) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (std::size_t i = 0; i < len; ++i) {
        hash ^= static_cast<std::uint64_t>(data[i]);
        hash *= 1099511628211ULL;
    }
    return hash;
}

// Hashes the immutable symbol/name sections between publics..natives and libraries..cod,
// which remain unaltered after code relocation and native pointer resolution.
std::uint64_t HashImmutableTables(const std::uint8_t* base, const AMX_HEADER& hdr) {
    std::uint64_t hash = 14695981039346656037ULL;
    auto mix = [&](std::int32_t start, std::int32_t end) {
        if (start >= static_cast<std::int32_t>(sizeof(AMX_HEADER)) && end > start && end <= hdr.cod) {
            const std::uint64_t sub = HashBytesFNV1a(base + start, static_cast<std::size_t>(end - start));
            hash ^= sub;
            hash *= 1099511628211ULL;
        }
    };
    mix(hdr.publics, hdr.natives);
    mix(hdr.libraries, hdr.cod);
    return hash;
}

bool ReadAmxFileFingerprintAndDebug(
    const std::filesystem::path& file_path,
    const AmxFingerprint& expected_fp,
    std::shared_ptr<const ParsedDebugInfo>& out_info) {

    std::FILE* file = OpenBinaryRead(file_path);
    if (!file) {
        return false;
    }

    auto close_file = [&]() {
        if (file) {
            std::fclose(file);
            file = nullptr;
        }
    };

    AMX_HEADER hdr{};
    if (std::fread(&hdr, sizeof(hdr), 1, file) != 1) {
        close_file();
        return false;
    }
    if (hdr.magic != AMX_MAGIC || (hdr.flags & AMX_FLAG_DEBUG) == 0) {
        close_file();
        return false;
    }
    if (hdr.cod < static_cast<std::int32_t>(sizeof(AMX_HEADER)) ||
        static_cast<std::size_t>(hdr.cod) > kMaxHeaderPrefixBytes ||
        hdr.size <= static_cast<std::int32_t>(sizeof(AMX_HEADER)) ||
        hdr.dat < hdr.cod) {
        close_file();
        return false;
    }

    // Fast header field comparison before reading tables or debug chunk.
    AmxFingerprint file_fp;
    file_fp.header = hdr;
    if (file_fp.header.size != expected_fp.header.size ||
        file_fp.header.cod != expected_fp.header.cod ||
        file_fp.header.dat != expected_fp.header.dat ||
        file_fp.header.publics != expected_fp.header.publics ||
        file_fp.header.natives != expected_fp.header.natives ||
        file_fp.header.libraries != expected_fp.header.libraries ||
        file_fp.header.nametable != expected_fp.header.nametable) {
        close_file();
        return false;
    }

    std::vector<std::uint8_t> prefix(static_cast<std::size_t>(hdr.cod));
    std::rewind(file);
    if (std::fread(prefix.data(), 1, prefix.size(), file) != prefix.size()) {
        close_file();
        return false;
    }

    file_fp.tables_hash = HashImmutableTables(prefix.data(), hdr);
    file_fp.valid = true;
    if (!expected_fp.Matches(file_fp)) {
        close_file();
        return false;
    }

    // Check total file size and seek to AMX_DBG header at offset hdr.size.
    if (std::fseek(file, 0L, SEEK_END) != 0) {
        close_file();
        return false;
    }
    const long file_len = std::ftell(file);
    if (file_len <= hdr.size || static_cast<std::size_t>(file_len - hdr.size) < sizeof(AmxDbgHdr)) {
        close_file();
        return false;
    }
    if (std::fseek(file, hdr.size, SEEK_SET) != 0) {
        close_file();
        return false;
    }

    AmxDbgHdr dbg_hdr{};
    if (std::fread(&dbg_hdr, sizeof(dbg_hdr), 1, file) != 1) {
        close_file();
        return false;
    }
    if (dbg_hdr.magic != kAmxDbgMagic || dbg_hdr.size < sizeof(AmxDbgHdr) ||
        dbg_hdr.size > kMaxDebugChunkBytes) {
        close_file();
        return false;
    }

    // Clamp to actual remaining file bytes (pawncc 3.2 can record dbg_hdr.size larger than EOF - hdr.size).
    const std::size_t avail = static_cast<std::size_t>(file_len - hdr.size);
    const std::size_t read_total = std::min<std::size_t>(dbg_hdr.size, avail);
    if (read_total < sizeof(AmxDbgHdr)) {
        close_file();
        return false;
    }

    std::vector<std::uint8_t> dbg_buf(read_total);
    std::memcpy(dbg_buf.data(), &dbg_hdr, sizeof(dbg_hdr));
    const std::size_t remaining = read_total - sizeof(dbg_hdr);
    if (remaining > 0 && std::fread(dbg_buf.data() + sizeof(dbg_hdr), 1, remaining, file) != remaining) {
        close_file();
        return false;
    }
    close_file();

    auto parsed = std::make_shared<ParsedDebugInfo>();
    const ucell codesize = static_cast<ucell>(hdr.dat - hdr.cod);
    if (!ParseDebugBuffer(dbg_buf.data(), dbg_buf.size(), codesize, *parsed)) {
        return false;
    }

    out_info = std::move(parsed);
    return true;
}

} // namespace

bool AmxFingerprint::Matches(const AmxFingerprint& other) const {
    if (!valid || !other.valid) {
        return false;
    }
    return header.size == other.header.size &&
           header.magic == other.header.magic &&
           header.file_version == other.header.file_version &&
           header.amx_version == other.header.amx_version &&
           header.defsize == other.header.defsize &&
           header.cod == other.header.cod &&
           header.dat == other.header.dat &&
           header.hea == other.header.hea &&
           header.stp == other.header.stp &&
           header.cip == other.header.cip &&
           header.publics == other.header.publics &&
           header.natives == other.header.natives &&
           header.libraries == other.header.libraries &&
           header.pubvars == other.header.pubvars &&
           header.tags == other.header.tags &&
           header.nametable == other.header.nametable &&
           tables_hash == other.tables_hash;
}

void SetEnabled(bool enabled) {
    g_enabled.store(enabled, std::memory_order_relaxed);
}

bool IsEnabled() {
    return g_enabled.load(std::memory_order_relaxed);
}

void ResetSearchPaths() {
    std::lock_guard<std::mutex> lock(g_search_mutex);
    g_search_paths = {"gamemodes", "filterscripts"};
}

void AddSearchPath(std::string path) {
    if (path.empty()) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_search_mutex);
    if (std::find(g_search_paths.begin(), g_search_paths.end(), path) == g_search_paths.end()) {
        g_search_paths.push_back(std::move(path));
    }
}

AmxFingerprint ComputeFingerprintFromMemory(const AMX* amx) {
    AmxFingerprint fp;
    if (!amx || !amx->base) {
        return fp;
    }
    AMX_HEADER hdr{};
    std::memcpy(&hdr, amx->base, sizeof(hdr));
    if (hdr.magic != AMX_MAGIC || hdr.cod < static_cast<std::int32_t>(sizeof(AMX_HEADER)) || hdr.dat < hdr.cod) {
        return fp;
    }
    fp.header = hdr;
    fp.tables_hash = HashImmutableTables(amx->base, hdr);
    fp.valid = true;
    return fp;
}

std::shared_ptr<const ParsedDebugInfo> LoadDebugInfoForScript(const AmxFingerprint& expected_fp) {
    if (!expected_fp.valid || !IsEnabled()) {
        return nullptr;
    }

    std::vector<std::string> dirs;
    {
        std::lock_guard<std::mutex> lock(g_search_mutex);
        dirs = g_search_paths;
    }

    for (const std::string& dir_str : dirs) {
        std::error_code ec;
        const std::filesystem::path dir = PathFromUtf8(dir_str);
        if (!std::filesystem::is_directory(dir, ec)) {
            continue;
        }
        std::filesystem::recursive_directory_iterator it(
            dir, std::filesystem::directory_options::skip_permission_denied, ec);
        std::filesystem::recursive_directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code fe;
            if (!it->is_regular_file(fe) || !HasAmxExtension(it->path())) {
                continue;
            }
            std::shared_ptr<const ParsedDebugInfo> parsed;
            if (ReadAmxFileFingerprintAndDebug(it->path(), expected_fp, parsed)) {
                return parsed;
            }
        }
    }
    return nullptr;
}

std::vector<ucell> WalkFrames(const std::uint8_t* data, std::size_t stp, cell initial_cip, cell initial_frm, cell stk) {
    std::vector<ucell> cips;
    if (!data || stp == 0 || initial_cip < 0) {
        return cips;
    }

    cips.push_back(static_cast<ucell>(initial_cip));

    cell frm = initial_frm;
    for (std::size_t depth = 0; depth < kMaxFrames; ++depth) {
        if (frm < 0 || frm < stk) {
            break;
        }
        const std::size_t ufrm = static_cast<std::size_t>(frm);
        if ((ufrm % sizeof(cell)) != 0 || ufrm > stp || (stp - ufrm) < 2 * sizeof(cell)) {
            break;
        }

        cell prev_frm = 0;
        cell ret_cip = 0;
        std::memcpy(&prev_frm, data + ufrm, sizeof(cell));
        std::memcpy(&ret_cip, data + ufrm + sizeof(cell), sizeof(cell));

        if (prev_frm <= frm || prev_frm == 0 || static_cast<std::size_t>(prev_frm) >= stp) {
            break;
        }
        if (ret_cip > 0) {
            // Return address points immediately past CALL (onto the next statement's BREAK);
            // subtract 1 byte so lookup maps back to the caller statement's line.
            cips.push_back(static_cast<ucell>(ret_cip - 1));
        }
        frm = prev_frm;
    }
    return cips;
}

std::vector<ucell> CaptureAddresses(AMX* amx) {
    if (!IsEnabled() || !amx || !amx->base) {
        return {};
    }
    if ((amx->flags & AMX_FLAG_JITC) != 0) {
        return {};
    }

    AMX_HEADER hdr{};
    std::memcpy(&hdr, amx->base, sizeof(AMX_HEADER));
    if (hdr.magic != AMX_MAGIC || hdr.size <= static_cast<std::int32_t>(sizeof(AMX_HEADER)) || hdr.dat < 0) {
        return {};
    }
    if ((hdr.flags & AMX_FLAG_DEBUG) == 0 && (amx->flags & AMX_FLAG_DEBUG) == 0) {
        return {};
    }
    if (amx->stp <= 0) {
        return {};
    }

    const std::uint8_t* data = amx->data ? amx->data : (amx->base + hdr.dat);
    if (!data) {
        return {};
    }

    return WalkFrames(data, static_cast<std::size_t>(amx->stp), amx->cip, amx->frm, amx->stk);
}

bool ParseDebugBuffer(const std::uint8_t* dbg_data, std::size_t dbg_size, ucell codesize, ParsedDebugInfo& out) {
    out.files.clear();
    out.lines.clear();
    out.codesize = codesize;

    if (!dbg_data || dbg_size < sizeof(AmxDbgHdr)) {
        return false;
    }

    AmxDbgHdr hdr{};
    std::memcpy(&hdr, dbg_data, sizeof(AmxDbgHdr));
    if (hdr.magic != kAmxDbgMagic || hdr.size < sizeof(AmxDbgHdr) || hdr.size > kMaxDebugChunkBytes) {
        return false;
    }
    const std::size_t chunk_size = std::min(dbg_size, static_cast<std::size_t>(hdr.size));
    if (chunk_size < sizeof(AmxDbgHdr) || hdr.files == 0 || (hdr.lines == 0 && chunk_size < kUint16WrapStep * sizeof(AmxDbgLine))) {
        return false;
    }

    std::size_t cursor = sizeof(AmxDbgHdr);
    out.files.reserve(static_cast<std::size_t>(hdr.files));

    for (std::uint16_t i = 0; i < hdr.files; ++i) {
        if (cursor > chunk_size || (chunk_size - cursor) < sizeof(ucell) + 1) {
            out.files.clear();
            return false;
        }
        ucell addr = 0;
        std::memcpy(&addr, dbg_data + cursor, sizeof(ucell));
        cursor += sizeof(ucell);

        const char* name_start = reinterpret_cast<const char*>(dbg_data + cursor);
        const std::size_t remaining = chunk_size - cursor;
        const void* nul = std::memchr(name_start, '\0', remaining);
        if (!nul) {
            out.files.clear();
            return false;
        }
        const std::size_t name_len = static_cast<const char*>(nul) - name_start;
        out.files.push_back(ParsedDebugInfo::FileEntry{addr, std::string(name_start, name_len)});
        cursor += name_len + 1;
    }

    const std::size_t min_tail =
        static_cast<std::size_t>(hdr.symbols) * sizeof(AmxDbgSymMin) +
        static_cast<std::size_t>(hdr.tags) * sizeof(AmxDbgTagMin) +
        static_cast<std::size_t>(hdr.automatons) * sizeof(AmxDbgMachineMin) +
        static_cast<std::size_t>(hdr.states) * sizeof(AmxDbgStateMin);
    if (min_tail > chunk_size || cursor > chunk_size - min_tail) {
        out.files.clear();
        return false;
    }
    const std::size_t linetbl_max = chunk_size - min_tail;

    std::uint32_t real_lines = static_cast<std::uint32_t>(hdr.lines);
    if (real_lines > (linetbl_max - cursor) / sizeof(AmxDbgLine)) {
        out.files.clear();
        return false;
    }

    const std::size_t line_start_cursor = cursor;
    cursor += static_cast<std::size_t>(real_lines) * sizeof(AmxDbgLine);

    ucell prev_last_addr = 0;
    if (real_lines > 0) {
        AmxDbgLine last_entry{};
        std::memcpy(&last_entry, dbg_data + cursor - sizeof(AmxDbgLine), sizeof(AmxDbgLine));
        prev_last_addr = last_entry.address;
    }

    // Recover real line count when > 65,535 lines overflowed the 16-bit header field.
    while ((linetbl_max - cursor) / sizeof(AmxDbgLine) >= kUint16WrapStep) {
        AmxDbgLine first_entry{};
        AmxDbgLine last_entry{};
        std::memcpy(&first_entry, dbg_data + cursor, sizeof(AmxDbgLine));
        std::memcpy(&last_entry, dbg_data + cursor + (kUint16WrapStep - 1) * sizeof(AmxDbgLine), sizeof(AmxDbgLine));

        if (real_lines > 0 && first_entry.address < prev_last_addr) {
            break;
        }
        if (first_entry.address >= codesize || last_entry.address >= codesize ||
            last_entry.address < first_entry.address) {
            break;
        }
        real_lines += static_cast<std::uint32_t>(kUint16WrapStep);
        prev_last_addr = last_entry.address;
        cursor += kUint16WrapStep * sizeof(AmxDbgLine);
    }

    if (real_lines == 0) {
        out.files.clear();
        return false;
    }

    out.lines.resize(real_lines);
    for (std::uint32_t i = 0; i < real_lines; ++i) {
        AmxDbgLine entry{};
        std::memcpy(&entry, dbg_data + line_start_cursor + static_cast<std::size_t>(i) * sizeof(AmxDbgLine), sizeof(AmxDbgLine));
        out.lines[i] = ParsedDebugInfo::LineEntry{entry.address, entry.line};
    }

    return true;
}

std::string ParsedDebugInfo::ResolveLines(std::span<const ucell> cips) const {
    if (files.empty() || lines.empty() || cips.empty()) {
        return {};
    }

    auto resolve_one = [&](ucell cip, std::string_view& out_file, std::int32_t& out_line) -> bool {
        const FileEntry* matched_file = nullptr;
        for (const auto& fe : files) {
            if (fe.address <= cip) {
                matched_file = &fe;
            } else {
                break;
            }
        }
        if (!matched_file || matched_file->name.empty()) {
            return false;
        }

        // Pawn compilers emit each line record with the start CIP of that statement,
        // so the executing CIP belongs to the last entry with entry.address <= cip.
        std::size_t lo = 0;
        std::size_t hi = lines.size();
        while (lo < hi) {
            const std::size_t mid = lo + (hi - lo) / 2;
            if (lines[mid].address <= cip) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }

        if (lo == 0) {
            return false;
        }
        const std::size_t idx = lo - 1;
        if (lines[idx].line < 0) {
            return false;
        }
        out_file = matched_file->name;
        out_line = lines[idx].line + 1;
        return true;
    };

    std::string result;
    bool first = true;
    for (ucell cip : cips) {
        std::string_view file;
        std::int32_t line = 0;
        if (!resolve_one(cip, file, line)) {
            continue;
        }
        if (first) {
            result.push_back('(');
            first = false;
        } else {
            result.append(" -> ");
        }
        result.append(file);
        result.push_back(':');
        result.append(std::to_string(line));
    }
    if (!first) {
        result.push_back(')');
    }
    return result;
}

std::string ResolveFromDebugBuffer(const std::uint8_t* dbg_data, std::size_t dbg_size, std::span<const ucell> cips) {
    if (!dbg_data || dbg_size < sizeof(AmxDbgHdr) || cips.empty()) {
        return {};
    }
    ParsedDebugInfo parsed;
    if (!ParseDebugBuffer(dbg_data, dbg_size, (std::numeric_limits<ucell>::max)(), parsed)) {
        return {};
    }
    return parsed.ResolveLines(cips);
}

std::string Resolve(AMX* amx, std::span<const ucell> cips) {
    if (!IsEnabled() || !amx || cips.empty()) {
        return {};
    }
    const auto info = ScriptRegistry::Instance().GetOrLoadDebugInfo(amx);
    if (!info) {
        return {};
    }
    return info->ResolveLines(cips);
}

std::string CaptureAndResolve(AMX* amx) {
    if (!IsEnabled() || !amx) {
        return {};
    }
    const auto cips = CaptureAddresses(amx);
    if (cips.empty()) {
        return {};
    }
    return Resolve(amx, cips);
}

} // namespace mysqlplus::debug_trace
