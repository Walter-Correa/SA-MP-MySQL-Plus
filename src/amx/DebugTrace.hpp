#pragma once

#include <amx/amx.h>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace mysqlplus::debug_trace {

struct AmxFingerprint {
    AMX_HEADER header{};
    std::uint64_t tables_hash = 0;
    bool valid = false;

    bool Matches(const AmxFingerprint& other) const;
};

struct ParsedDebugInfo {
    struct FileEntry {
        ucell address = 0;
        std::string name;
    };
    struct LineEntry {
        ucell address = 0;
        std::int32_t line = 0;
    };

    std::vector<FileEntry> files;
    std::vector<LineEntry> lines;
    ucell codesize = 0;

    std::string ResolveLines(std::span<const ucell> cips) const;
};

// Controls global debug info resolution (e.g. from server.cfg logcore_debuginfo 0).
void SetEnabled(bool enabled);
bool IsEnabled();

// Configures disk directories searched when matching an in-memory AMX to its .amx file.
void ResetSearchPaths();
void AddSearchPath(std::string path);

// Computes an immutable fingerprint from a loaded AMX header and symbol/name tables.
AmxFingerprint ComputeFingerprintFromMemory(const AMX* amx);

// Scans configured search paths once for a .amx file matching expected_fp and parses its debug info (<= 64 MB).
std::shared_ptr<const ParsedDebugInfo> LoadDebugInfoForScript(const AmxFingerprint& expected_fp);

// Captures the current AMX call stack instruction offsets without resolving symbols.
// Safe on AMX without debug info, with JIT enabled, or with corrupted frames.
std::vector<ucell> CaptureAddresses(AMX* amx);

// Resolves previously captured instruction offsets via the script's cached/disk debug info.
// Must be called on the server main thread if the disk debug info has not yet been loaded.
// Returns "(file:line -> ...)" or empty string if unavailable/invalid.
std::string Resolve(AMX* amx, std::span<const ucell> cips);

// Convenience helper for synchronous native logging on the server thread.
std::string CaptureAndResolve(AMX* amx);

// Pure bounds-checked parser for a raw AMX_DBG buffer.
bool ParseDebugBuffer(const std::uint8_t* dbg_data, std::size_t dbg_size, ucell codesize, ParsedDebugInfo& out);

// Convenience wrapper parsing dbg_data and resolving cips in one step (for unit tests).
std::string ResolveFromDebugBuffer(const std::uint8_t* dbg_data, std::size_t dbg_size, std::span<const ucell> cips);

// Pure bounds-checked stack walker against raw AMX data memory.
std::vector<ucell> WalkFrames(const std::uint8_t* data, std::size_t stp, cell initial_cip, cell initial_frm, cell stk);

} // namespace mysqlplus::debug_trace
