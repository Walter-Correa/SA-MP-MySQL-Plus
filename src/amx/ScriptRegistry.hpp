#pragma once

#include "amx/DebugTrace.hpp"

#include <amx/amx.h>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mysqlplus {

class ScriptRegistry {
public:
    static ScriptRegistry& Instance();

    // Registers an AMX instance and returns its generation (> 0).
    // If already registered, returns its existing generation without bumping it.
    std::uint64_t Register(AMX* amx);

    // Unregisters an AMX instance. Safe to call if not registered or nullptr.
    void Unregister(AMX* amx);

    // Returns current generation for amx, or 0 if not registered.
    std::uint64_t GetGeneration(AMX* amx) const;

    // Checks if amx is currently active with the exact given generation.
    bool IsValid(AMX* amx, std::uint64_t generation) const;

    // Every loaded script with its generation, in load order.
    std::vector<std::pair<AMX*, std::uint64_t>> Snapshot() const;

    // Lazily loads (at most once per script registration) and returns debug info for an active AMX.
    // Must be called from the server main thread.
    std::shared_ptr<const debug_trace::ParsedDebugInfo> GetOrLoadDebugInfo(AMX* amx);

    // Clears all entries (called on plugin unload).
    void Clear();

private:
    struct ScriptEntry {
        std::uint64_t generation = 0;
        debug_trace::AmxFingerprint fingerprint;
        bool debug_eligible = false;
        bool debug_lookup_attempted = false;
        std::shared_ptr<const debug_trace::ParsedDebugInfo> debug_info;
    };

    ScriptRegistry() = default;

    mutable std::mutex mutex_;
    std::unordered_map<AMX*, ScriptEntry> active_;
    std::uint64_t next_gen_ = 1;
};

} // namespace mysqlplus
