#include "amx/DebugTrace.hpp"
#include "entry/Host.hpp"
#include "mysqlplus/Version.hpp"
#include "natives/NativeTable.hpp"

#include <sdk.hpp>
#include <Server/Components/Pawn/pawn.hpp>

#include <cstdint>
#include <exception>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <vector>

extern void* pAMXFunctions;

namespace mysqlplus {

namespace {

void RegisterOmpScriptSearchPaths(ICore* core) {
    if (!core) {
        return;
    }
    const auto add_from_key = [&](StringView key, const char* default_base) {
        const std::size_t count = core->getConfig().getStringsCount(key);
        if (count == 0) {
            return;
        }
        std::vector<StringView> entries(count);
        const std::size_t got = core->getConfig().getStrings(key, Span<StringView>(entries.data(), entries.size()));
        for (std::size_t i = 0; i < got; ++i) {
            std::string entry(entries[i].data(), entries[i].size());
            const std::size_t ws = entry.find_first_of(" \t");
            if (ws != std::string::npos) {
                entry.resize(ws);
            }
            if (entry.empty()) {
                continue;
            }
            const std::filesystem::path p(entry);
            const std::filesystem::path parent = p.parent_path();
            if (!parent.empty()) {
                debug_trace::AddSearchPath(parent.string());
                if (!parent.is_absolute()) {
                    debug_trace::AddSearchPath((std::filesystem::path(default_base) / parent).string());
                }
            }
        }
    };

    add_from_key("pawn.main_scripts", "gamemodes");
    add_from_key("pawn.side_scripts", "filterscripts");
}

} // namespace

class MySqlPlusComponent final
    : public IComponent
    , public CoreEventHandler
    , public PawnEventHandler {
public:
    PROVIDE_UID(0x4D7953514C506C75ULL);

    StringView componentName() const override {
        return "SA-MP-MySQL-Plus";
    }

    SemanticVersion componentVersion() const override {
        return SemanticVersion(
            static_cast<std::uint8_t>(version::kMajor),
            static_cast<std::uint8_t>(version::kMinor),
            static_cast<std::uint8_t>(version::kPatch),
            0);
    }

    void onLoad(ICore* core) override {
        core_ = core;
    }

    void onInit(IComponentList* components) override {
        if (!core_ || !components) {
            return;
        }
        try {
            pawn_ = components->queryComponent<IPawnComponent>();
            if (pawn_) {
                pAMXFunctions = const_cast<void*>(static_cast<const void*>(pawn_->getAmxFunctions().data()));
            }

            std::string time_fmt;
            StringView ts_cfg = core_->getConfig().getString("logging.timestamp_format");
            if (!ts_cfg.empty()) {
                time_fmt.assign(ts_cfg.data(), ts_cfg.size());
            }

            const bool ok = Host::Instance().Initialize(
                time_fmt,
                true,
                [this](const std::string& msg) {
                    if (core_) {
                        core_->logLn(::LogLevel::Message, "%s", msg.c_str());
                    }
                });

            if (!ok) {
                return;
            }

            RegisterOmpScriptSearchPaths(core_);

            active_ = true;
            core_->getEventDispatcher().addEventHandler(this);
            if (pawn_) {
                pawn_->getEventDispatcher().addEventHandler(this);
            }
        } catch (const std::exception& ex) {
            if (core_) {
                core_->logLn(::LogLevel::Error, "plugin.mysql: onInit failed: %s", ex.what());
            }
        } catch (...) {
            if (core_) {
                core_->logLn(::LogLevel::Error, "plugin.mysql: onInit failed with unknown error.");
            }
        }
    }

    void onFree(IComponent* component) override {
        if (component == pawn_) {
            pawn_ = nullptr;
        }
    }

    // The server frees the components in no fixed order. When this one is freed before Pawn, the scripts are still
    // loaded and OnGameModeExit / OnFilterScriptExit run later, so the plugin stays active until the last script is
    // unloaded (onAmxUnload). The object is static: Pawn still calls it after free().
    void free() override {
        try {
            if (!active_) {
                return;
            }
            core_->getEventDispatcher().removeEventHandler(this);
            if (pawn_ && !loaded_scripts_.empty()) {
                shutdown_pending_ = true;
                return;
            }
            if (pawn_) {
                pawn_->getEventDispatcher().removeEventHandler(this);
            }
            Shutdown();
        } catch (const std::exception& ex) {
            if (core_) {
                core_->logLn(::LogLevel::Error, "plugin.mysql: free error: %s", ex.what());
            }
        } catch (...) {
        }
    }

    void reset() override {
    }

    void onTick(Microseconds, TimePoint) override {
        if (!active_) {
            return;
        }
        try {
            Host::Instance().OnTick();
        } catch (...) {
        }
    }

    void onAmxLoad(IPawnScript& script) override {
        if (!active_) {
            return;
        }
        try {
            AMX* amx = script.GetAMX();
            if (!amx) {
                return;
            }
            loaded_scripts_.insert(amx);
            Host::Instance().OnAmxLoad(amx);
            script.Register(GetNativeTable(), static_cast<int>(GetNativeCount()));
        } catch (const std::exception& ex) {
            if (core_) {
                core_->logLn(::LogLevel::Error, "plugin.mysql: onAmxLoad error: %s", ex.what());
            }
        } catch (...) {
            if (core_) {
                core_->logLn(::LogLevel::Error, "plugin.mysql: onAmxLoad failed with unknown error.");
            }
        }
    }

    void onAmxUnload(IPawnScript& script) override {
        if (!active_) {
            return;
        }
        try {
            AMX* amx = script.GetAMX();
            loaded_scripts_.erase(amx);
            Host::Instance().OnAmxUnload(amx);
            if (shutdown_pending_ && loaded_scripts_.empty()) {
                Shutdown();
            }
        } catch (const std::exception& ex) {
            if (core_) {
                core_->logLn(::LogLevel::Error, "plugin.mysql: onAmxUnload error: %s", ex.what());
            }
        } catch (...) {
        }
    }

private:
    void Shutdown() {
        active_ = false;
        shutdown_pending_ = false;
        Host::Instance().Shutdown();
    }

    ICore* core_ = nullptr;
    IPawnComponent* pawn_ = nullptr;
    std::unordered_set<AMX*> loaded_scripts_;
    bool active_ = false;
    bool shutdown_pending_ = false;
};

} // namespace mysqlplus

COMPONENT_ENTRY_POINT() {
    try {
        static mysqlplus::MySqlPlusComponent component;
        return &component;
    } catch (...) {
        return nullptr;
    }
}
