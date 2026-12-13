#include "amx/ScriptRegistry.hpp"

#include <algorithm>
#include <cstring>

namespace mysqlplus {

ScriptRegistry& ScriptRegistry::Instance() {
    static ScriptRegistry instance;
    return instance;
}

std::uint64_t ScriptRegistry::Register(AMX* amx) {
    if (!amx) {
        return 0;
    }

    debug_trace::AmxFingerprint fp;
    bool eligible = false;
    if (debug_trace::IsEnabled() && amx->base && (amx->flags & AMX_FLAG_JITC) == 0) {
        AMX_HEADER hdr{};
        std::memcpy(&hdr, amx->base, sizeof(hdr));
        if ((hdr.flags & AMX_FLAG_DEBUG) != 0 || (amx->flags & AMX_FLAG_DEBUG) != 0) {
            fp = debug_trace::ComputeFingerprintFromMemory(amx);
            eligible = fp.valid;
        }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = active_.find(amx);
    if (it != active_.end()) {
        return it->second.generation;
    }

    ScriptEntry entry;
    entry.generation = next_gen_++;
    entry.fingerprint = fp;
    entry.debug_eligible = eligible;
    const std::uint64_t gen = entry.generation;
    active_.emplace(amx, std::move(entry));
    return gen;
}

void ScriptRegistry::Unregister(AMX* amx) {
    if (!amx) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    active_.erase(amx);
}

std::uint64_t ScriptRegistry::GetGeneration(AMX* amx) const {
    if (!amx) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = active_.find(amx);
    return (it != active_.end()) ? it->second.generation : 0;
}

bool ScriptRegistry::IsValid(AMX* amx, std::uint64_t generation) const {
    if (!amx || generation == 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = active_.find(amx);
    return (it != active_.end()) && (it->second.generation == generation);
}

std::shared_ptr<const debug_trace::ParsedDebugInfo> ScriptRegistry::GetOrLoadDebugInfo(AMX* amx) {
    if (!amx || !debug_trace::IsEnabled()) {
        return nullptr;
    }

    std::uint64_t expected_gen = 0;
    debug_trace::AmxFingerprint expected_fp;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = active_.find(amx);
        if (it == active_.end() || !it->second.debug_eligible) {
            return nullptr;
        }
        if (it->second.debug_lookup_attempted) {
            return it->second.debug_info;
        }
        expected_gen = it->second.generation;
        expected_fp = it->second.fingerprint;
    }

    // Perform disk lookup without holding the registry mutex.
    auto parsed = debug_trace::LoadDebugInfoForScript(expected_fp);

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = active_.find(amx);
    if (it == active_.end() || it->second.generation != expected_gen) {
        return nullptr;
    }
    it->second.debug_lookup_attempted = true;
    it->second.debug_info = std::move(parsed);
    return it->second.debug_info;
}

std::vector<std::pair<AMX*, std::uint64_t>> ScriptRegistry::Snapshot() const {
    std::vector<std::pair<AMX*, std::uint64_t>> out;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        out.reserve(active_.size());
        for (const auto& kv : active_) {
            out.emplace_back(kv.first, kv.second.generation);
        }
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    return out;
}

void ScriptRegistry::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    active_.clear();
}

} // namespace mysqlplus
