#include "PluginLoader.h"
#include "PluginAPI.h"
#include "PluginCallbacks.h"
#include "PluginLogger.h"
#include "PluginManifest.h"
#include <windows.h>
#include <cstring>
#include <string>
#include <vector>

extern void Log(const char* fmt, ...);

namespace PluginLoader {

using Internal::EndsWithIgnoreCase;
using Internal::PluginManifest;
using Internal::ReadPluginManifest;

static std::vector<std::string> g_loadedManifestIds;
static size_t g_loadedPluginCount = 0;

static void LoadSinglePlugin(
    const std::string& fullPath,
    const std::string& displayName,
    const PluginManifest* manifest = NULL,
    const std::string& pluginFolder = std::string())
{
    Log("[PluginLoader] Loading plugin: %s (%s)...\n", displayName.c_str(), fullPath.c_str());
    const std::string pluginName = manifest != NULL ? manifest->name : displayName;

    PluginLoaderAPI pluginApi = {};
    if (manifest != NULL) {
        std::string logsDir;
        if (!Internal::InitializePluginLogger(
                manifest->id, manifest->name, pluginFolder, pluginApi, logsDir)) {
            Log("[PluginLoader] [ERROR] Could not create plugin log directory '%s' (Win32 Error: %lu)\n",
                logsDir.c_str(), GetLastError());
            return;
        }
    }

    HMODULE hMod = LoadLibraryExA(fullPath.c_str(), NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!hMod) {
        DWORD err = GetLastError();
        if (manifest != NULL) {
            Internal::DiscardPluginLogger(pluginApi.loggerContext);
        }
        Log("[PluginLoader] [ERROR] Failed to load %s (Win32 Error: %lu)\n", displayName.c_str(), err);
        return;
    }
    if (manifest != NULL) {
        Internal::RetainPluginLogger(pluginApi.loggerContext);
        g_loadedManifestIds.push_back(manifest->id);
    }
    ++g_loadedPluginCount;

    Log("[PluginLoader] [SUCCESS] Loaded '%s' at 0x%p\n", pluginName.c_str(), hMod);

    // Manifest plugins can opt into versioned APIs without breaking legacy entry points.
    typedef void (*PluginInitV3_t)(
        const PluginLoaderAPI*,
        const PluginGameAPI*);
    PluginInitV3_t pfnInitV3 = NULL;
    typedef void (*PluginInitV2_t)(const PluginLoaderAPI*);
    PluginInitV2_t pfnInitV2 = NULL;
    if (manifest != NULL) {
        pfnInitV3 = reinterpret_cast<PluginInitV3_t>(
            GetProcAddress(hMod, "PluginInitV3"));
        pfnInitV2 = reinterpret_cast<PluginInitV2_t>(GetProcAddress(hMod, "PluginInitV2"));
    }
    PluginGameAPI gameApi = {};
    gameApi.version = 2;
    gameApi.getGameFramework = Internal::GetGameFramework;
    gameApi.getLegoGame = Internal::GetLegoGame;
    typedef void (*PluginInit_t)();
    PluginInit_t pfnInit = NULL;
    if (pfnInitV3 == NULL && pfnInitV2 == NULL) {
        pfnInit = reinterpret_cast<PluginInit_t>(GetProcAddress(hMod, "PluginInit"));
    }
    if (pfnInit == NULL && pfnInitV2 == NULL && pfnInitV3 == NULL) {
        pfnInit = reinterpret_cast<PluginInit_t>(GetProcAddress(hMod, "ModInit"));
    }

    if (pfnInitV3 != NULL) {
        Log("[PluginLoader] Calling PluginInitV3() for %s...\n", pluginName.c_str());
        pfnInitV3(&pluginApi, &gameApi);
    } else if (pfnInitV2 != NULL) {
        Log("[PluginLoader] Calling PluginInitV2() for %s...\n", pluginName.c_str());
        pfnInitV2(&pluginApi);
    } else if (pfnInit != NULL) {
        Log("[PluginLoader] Calling plugin initialization for %s...\n", pluginName.c_str());
        pfnInit();
    }

    Internal::RegisterPluginCallbacks(hMod, pluginName);
}

static bool IsPluginIdLoaded(const std::string& id) {
    for (size_t i = 0; i < g_loadedManifestIds.size(); ++i) {
        if (g_loadedManifestIds[i] == id) return true;
    }
    return false;
}

void LoadPlugins() {
    char exePath[MAX_PATH];
    if (!GetModuleFileNameA(NULL, exePath, MAX_PATH)) {
        Log("[PluginLoader] [ERROR] Failed to retrieve module file path\n");
        return;
    }

    std::string gameDir = exePath;
    size_t slash = gameDir.find_last_of("\\/");
    if (slash != std::string::npos) {
        gameDir = gameDir.substr(0, slash);
    }

    std::string pluginsDir = gameDir + "\\plugins";

    // Create the plugins directory if it does not exist
    if (!CreateDirectoryA(pluginsDir.c_str(), NULL)) {
        DWORD err = GetLastError();
        if (err != ERROR_ALREADY_EXISTS) {
            Log("[PluginLoader] [WARN] Could not create plugins directory '%s' (Win32 Error: %lu)\n",
                pluginsDir.c_str(), err);
        }
    }

    Log("[PluginLoader] ====================================================\n");
    Log("[PluginLoader] Scanning for plugins in: %s\n", pluginsDir.c_str());

    // Scan subdirectories: plugins/<PluginFolder>/*.dll
    // Allows each plugin to have its own dedicated directory for configs, assets, etc.
    std::string subDirPattern = pluginsDir + "\\*";
    WIN32_FIND_DATAA fdSub;
    HANDLE hSub = FindFirstFileA(subDirPattern.c_str(), &fdSub);
    if (hSub != INVALID_HANDLE_VALUE) {
        do {
            if ((fdSub.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                std::strcmp(fdSub.cFileName, ".") != 0 &&
                std::strcmp(fdSub.cFileName, "..") != 0) {

                std::string folderName = fdSub.cFileName;

                // Skip directories starting with '.' or '_' (hidden/disabled)
                if (folderName[0] == '.' || folderName[0] == '_' || EndsWithIgnoreCase(folderName, ".disabled")) {
                    continue;
                }

                std::string pluginFolder = pluginsDir + "\\" + folderName;
                const std::string manifestPath = pluginFolder + "\\plugin.json";
                const DWORD manifestAttributes = GetFileAttributesA(manifestPath.c_str());
                if (manifestAttributes != INVALID_FILE_ATTRIBUTES) {
                    if ((manifestAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                        Log("[PluginLoader] [ERROR] '%s' is not a plugin.json file; skipping folder\n",
                            manifestPath.c_str());
                        continue;
                    }
                    PluginManifest manifest;
                    std::string error;
                    if (!ReadPluginManifest(manifestPath, manifest, error)) {
                        Log("[PluginLoader] [ERROR] Invalid manifest '%s': %s; skipping folder\n",
                            manifestPath.c_str(), error.c_str());
                        continue;
                    }
                    if (IsPluginIdLoaded(manifest.id)) {
                        Log("[PluginLoader] [ERROR] Duplicate plugin id '%s'; skipping folder\n",
                            manifest.id.c_str());
                        continue;
                    }
                    const std::string fullDllPath = pluginFolder + "\\" + manifest.entryDll;
                    const DWORD dllAttributes = GetFileAttributesA(fullDllPath.c_str());
                    if (dllAttributes == INVALID_FILE_ATTRIBUTES ||
                        (dllAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                        Log("[PluginLoader] [ERROR] Manifest entry DLL '%s' does not exist; skipping plugin\n",
                            fullDllPath.c_str());
                        continue;
                    }
                    LoadSinglePlugin(fullDllPath, manifest.name, &manifest, pluginFolder);
                    continue;
                }
                const DWORD manifestError = GetLastError();
                if (manifestError != ERROR_FILE_NOT_FOUND && manifestError != ERROR_PATH_NOT_FOUND) {
                    Log("[PluginLoader] [ERROR] Could not inspect manifest '%s' (Win32 Error: %lu); skipping folder\n",
                        manifestPath.c_str(), manifestError);
                    continue;
                }

                std::string dllPattern = pluginFolder + "\\*.dll";
                WIN32_FIND_DATAA fdDll;
                HANDLE hDll = FindFirstFileA(dllPattern.c_str(), &fdDll);
                if (hDll != INVALID_HANDLE_VALUE) {
                    do {
                        if (!(fdDll.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                            std::string dllName = fdDll.cFileName;
                            if (!EndsWithIgnoreCase(dllName, ".disabled") && dllName[0] != '_') {
                                std::string fullDllPath = pluginFolder + "\\" + dllName;
                                std::string displayName = folderName + "/" + dllName;
                                LoadSinglePlugin(fullDllPath, displayName);
                            }
                        }
                    } while (FindNextFileA(hDll, &fdDll));
                    FindClose(hDll);
                }
            }
        } while (FindNextFileA(hSub, &fdSub));
        FindClose(hSub);
    }

    // Scan root of plugins: plugins/*.dll (for loose single-file plugins)
    std::string loosePattern = pluginsDir + "\\*.dll";
    WIN32_FIND_DATAA fdLoose;
    HANDLE hLoose = FindFirstFileA(loosePattern.c_str(), &fdLoose);
    if (hLoose != INVALID_HANDLE_VALUE) {
        do {
            if (!(fdLoose.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                std::string dllName = fdLoose.cFileName;
                if (!EndsWithIgnoreCase(dllName, ".disabled") && dllName[0] != '_') {
                    std::string fullDllPath = pluginsDir + "\\" + dllName;
                    LoadSinglePlugin(fullDllPath, dllName);
                }
            }
        } while (FindNextFileA(hLoose, &fdLoose));
        FindClose(hLoose);
    }

    Internal::InstallPluginCallbacksHook();

    Log("[PluginLoader] Plugin scan complete. Loaded %zu plugin(s).\n", g_loadedPluginCount);
    Log("[PluginLoader] ====================================================\n");
}

} // namespace PluginLoader
