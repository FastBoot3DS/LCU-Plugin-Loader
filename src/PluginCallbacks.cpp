#include "PluginCallbacks.h"

#include <MinHook.h>
#include <windows.h>
#include <cstring>
#include <stdint.h>
#include <vector>

extern void Log(const char* fmt, ...);

namespace PluginLoader {
namespace Internal {
namespace {

constexpr uintptr_t kGameProcessRva = 0x400A0;
const BYTE kGameProcessSignature[] = {
    0x40, 0x53, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x8B,
    0x05, 0xD3, 0x59, 0x16, 0x01, 0x48, 0x33, 0xC4
};

using PluginCallback = void (*)();
using PluginContextCallback = void (*)(void*);
using GameProcessFunction = int (*)(void*);

struct PluginCallbacks {
    PluginCallback update;
    PluginContextCallback updateWithContext;
    PluginCallback shutdown;
};

std::vector<PluginCallbacks> g_pluginCallbacks;
GameProcessFunction g_originalGameProcess = nullptr;
bool g_gameProcessHookInstalled = false;
bool g_shutdownCallbacksDispatched = false;

int GameProcessHook(void* gameFramework) {
    const int shouldContinue = g_originalGameProcess(gameFramework);

    if (shouldContinue != 0 && !g_shutdownCallbacksDispatched) {
        for (const auto& callbacks : g_pluginCallbacks) {
            if (callbacks.updateWithContext != nullptr) {
                callbacks.updateWithContext(gameFramework);
            } else if (callbacks.update != nullptr) {
                callbacks.update();
            }
        }
    } else if (!g_shutdownCallbacksDispatched) {
        g_shutdownCallbacksDispatched = true;
        for (const auto& callbacks : g_pluginCallbacks) {
            if (callbacks.shutdown != nullptr) {
                callbacks.shutdown();
            }
        }
    }

    return shouldContinue;
}

bool IsExecutableProtection(DWORD protection) {
    switch (protection & 0xFF) {
    case PAGE_EXECUTE_READ:
    case PAGE_EXECUTE_READWRITE:
    case PAGE_EXECUTE_WRITECOPY:
        return true;
    default:
        return false;
    }
}

} // namespace

void RegisterPluginCallbacks(HMODULE module, const std::string& pluginName) {
    const auto updateCallback =
        reinterpret_cast<PluginCallback>(GetProcAddress(module, "PluginUpdate"));
    const auto updateWithContextCallback =
        reinterpret_cast<PluginContextCallback>(GetProcAddress(module, "PluginUpdateWithContext"));
    const auto shutdownCallback =
        reinterpret_cast<PluginCallback>(GetProcAddress(module, "PluginShutdown"));
    if (updateCallback != nullptr || updateWithContextCallback != nullptr ||
        shutdownCallback != nullptr) {
        g_pluginCallbacks.push_back({
            updateCallback,
            updateWithContextCallback,
            shutdownCallback
        });
        Log("[PluginLoader] Registered frame callbacks for %s.\n", pluginName.c_str());
    }
}

void InstallPluginCallbacksHook() {
    if (g_gameProcessHookInstalled || g_pluginCallbacks.empty()) return;

    HMODULE executable = GetModuleHandleA(nullptr);
    if (executable == nullptr) {
        Log("[PluginLoader] [ERROR] Could not locate the game executable for the update hook.\n");
        return;
    }

    const auto moduleBase = reinterpret_cast<uintptr_t>(executable);
    auto* target = reinterpret_cast<BYTE*>(moduleBase + kGameProcessRva);
    MEMORY_BASIC_INFORMATION moduleInfo = {};
    MEMORY_BASIC_INFORMATION targetInfo = {};
    if (VirtualQuery(executable, &moduleInfo, sizeof(moduleInfo)) == 0 ||
        VirtualQuery(target, &targetInfo, sizeof(targetInfo)) == 0 ||
        targetInfo.AllocationBase != moduleInfo.AllocationBase ||
        targetInfo.State != MEM_COMMIT ||
        !IsExecutableProtection(targetInfo.Protect)) {
        Log("[PluginLoader] [ERROR] Game update hook address is not executable memory.\n");
        return;
    }

    const auto targetAddress = reinterpret_cast<uintptr_t>(target);
    const auto regionStart = reinterpret_cast<uintptr_t>(targetInfo.BaseAddress);
    const auto bytesRemaining = targetInfo.RegionSize - (targetAddress - regionStart);
    if (bytesRemaining < sizeof(kGameProcessSignature)) {
        Log("[PluginLoader] [ERROR] Game update hook signature crosses a memory region boundary.\n");
        return;
    }

    if (std::memcmp(target, kGameProcessSignature, sizeof(kGameProcessSignature)) != 0) {
        Log("[PluginLoader] [ERROR] Game update hook signature mismatch; this game build is unsupported.\n");
        return;
    }

    const auto initializeResult = MH_Initialize();
    if (initializeResult != MH_OK && initializeResult != MH_ERROR_ALREADY_INITIALIZED) {
        Log("[PluginLoader] [ERROR] MinHook initialization failed (%d).\n",
            static_cast<int>(initializeResult));
        return;
    }

    const auto createResult = MH_CreateHook(
        target,
        reinterpret_cast<LPVOID>(&GameProcessHook),
        reinterpret_cast<LPVOID*>(&g_originalGameProcess));
    if (createResult != MH_OK) {
        Log("[PluginLoader] [ERROR] Could not create the game update hook (%d).\n",
            static_cast<int>(createResult));
        return;
    }

    const auto enableResult = MH_EnableHook(target);
    if (enableResult != MH_OK) {
        MH_RemoveHook(target);
        g_originalGameProcess = nullptr;
        Log("[PluginLoader] [ERROR] Could not enable the game update hook (%d).\n",
            static_cast<int>(enableResult));
        return;
    }

    g_gameProcessHookInstalled = true;
    Log("[PluginLoader] Game-thread plugin update hook installed at %p.\n", target);
}

} // namespace Internal
} // namespace PluginLoader
