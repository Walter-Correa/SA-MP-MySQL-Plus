#include "entry/Host.hpp"
#include "natives/NativeTable.hpp"

#include <plugincommon.h>
#include <amx/amx.h>

#include <exception>
#include <fstream>
#include <string>

extern void* pAMXFunctions;

namespace {

using LogPrintfFn = void (*)(const char* format, ...);
LogPrintfFn g_logprintf = nullptr;

struct ServerCfgLogSettings {
    std::string logtimeformat;
    bool debuginfo = true;
};

void SafeConsolePrint(const char* prefix, const char* msg) noexcept {
    if (!g_logprintf) {
        return;
    }
    try {
        g_logprintf("%s%s", prefix ? prefix : "", msg ? msg : "");
    } catch (...) {
    }
}

ServerCfgLogSettings ReadServerCfgSettings() {
    ServerCfgLogSettings settings;
    std::ifstream file("server.cfg");
    if (!file.is_open()) {
        return settings;
    }
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos) {
            continue;
        }
        const std::string trimmed = line.substr(first);
        if (trimmed.rfind("logtimeformat", 0) == 0 &&
            (trimmed.size() == 13 || trimmed[13] == ' ' || trimmed[13] == '\t')) {
            const std::size_t val_pos = trimmed.find_first_not_of(" \t", 13);
            if (val_pos != std::string::npos) {
                settings.logtimeformat = trimmed.substr(val_pos);
            }
        } else if (trimmed.rfind("logcore_debuginfo", 0) == 0 &&
                   (trimmed.size() == 17 || trimmed[17] == ' ' || trimmed[17] == '\t')) {
            const std::size_t val_pos = trimmed.find_first_not_of(" \t", 17);
            if (val_pos != std::string::npos) {
                const std::string val = trimmed.substr(val_pos);
                settings.debuginfo = (val != "0" && val != "false" && val != "FALSE");
            }
        }
    }
    return settings;
}

} // namespace

PLUGIN_EXPORT unsigned int PLUGIN_CALL Supports() {
    return SUPPORTS_VERSION | SUPPORTS_AMX_NATIVES | SUPPORTS_PROCESS_TICK;
}

PLUGIN_EXPORT bool PLUGIN_CALL Load(void** ppData) {
    if (!ppData) {
        return false;
    }
    try {
        pAMXFunctions = ppData[PLUGIN_DATA_AMX_EXPORTS];
        g_logprintf = reinterpret_cast<LogPrintfFn>(ppData[PLUGIN_DATA_LOGPRINTF]);

        const ServerCfgLogSettings cfg = ReadServerCfgSettings();
        return mysqlplus::Host::Instance().Initialize(
            cfg.logtimeformat,
            cfg.debuginfo,
            [](const std::string& msg) {
                SafeConsolePrint("", msg.c_str());
            });
    } catch (const std::exception& ex) {
        SafeConsolePrint(" >> plugin.mysql: Load failed: ", ex.what());
        return false;
    } catch (...) {
        SafeConsolePrint(" >> plugin.mysql: Load failed with unknown error.", "");
        return false;
    }
}

PLUGIN_EXPORT void PLUGIN_CALL Unload() {
    try {
        mysqlplus::Host::Instance().Shutdown();
    } catch (const std::exception& ex) {
        SafeConsolePrint(" >> plugin.mysql: Unload error: ", ex.what());
    } catch (...) {
        SafeConsolePrint(" >> plugin.mysql: Unload failed with unknown error.", "");
    }
}

PLUGIN_EXPORT int PLUGIN_CALL AmxLoad(AMX* amx) {
    try {
        if (!mysqlplus::Host::Instance().IsInitialized()) {
            return AMX_ERR_NONE;
        }
        mysqlplus::Host::Instance().OnAmxLoad(amx);
        return amx_Register(amx, mysqlplus::GetNativeTable(), -1);
    } catch (const std::exception& ex) {
        SafeConsolePrint(" >> plugin.mysql: AmxLoad error: ", ex.what());
        return AMX_ERR_NONE;
    } catch (...) {
        SafeConsolePrint(" >> plugin.mysql: AmxLoad failed with unknown error.", "");
        return AMX_ERR_NONE;
    }
}

PLUGIN_EXPORT int PLUGIN_CALL AmxUnload(AMX* amx) {
    try {
        mysqlplus::Host::Instance().OnAmxUnload(amx);
    } catch (const std::exception& ex) {
        SafeConsolePrint(" >> plugin.mysql: AmxUnload error: ", ex.what());
    } catch (...) {
    }
    return AMX_ERR_NONE;
}

PLUGIN_EXPORT void PLUGIN_CALL ProcessTick() {
    try {
        mysqlplus::Host::Instance().OnTick();
    } catch (...) {
    }
}
