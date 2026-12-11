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
// The reference instruction and global RVA are from the verified PC build.
constexpr uintptr_t kGameFrameworkReferenceRva = 0x4046B;
constexpr uintptr_t kGameFrameworkGlobalRva = 0x1C69EB8;
const BYTE kGameFrameworkReferenceSignature[] = {
    0x48, 0x8B, 0x0D, 0x46, 0x9A, 0xC2, 0x01
};

using PluginCallback = void (*)();
using PluginContextCallback = void (*)(void*);
using GameProcessFunction = int (*)(void*);

struct PluginCallbacks {
    PluginCallback update;
    PluginContextCallback updateWithContext;
    PluginCallback shutdown;
};

INIT_ONCE g_gameFrameworkInitOnce = INIT_ONCE_STATIC_INIT;
PVOID volatile* g_gameFrameworkGlobal = nullptr;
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

bool IsReadableProtection(DWORD protection) {
    if ((protection & PAGE_GUARD) != 0) return false;
    switch (protection & 0xFF) {
    case PAGE_READONLY:
    case PAGE_READWRITE:
    case PAGE_WRITECOPY:
    case PAGE_EXECUTE_READ:
    case PAGE_EXECUTE_READWRITE:
    case PAGE_EXECUTE_WRITECOPY:
        return true;
    default:
        return false;
    }
}

BOOL CALLBACK ResolveGameFrameworkGlobal(PINIT_ONCE, PVOID, PVOID*) {
    HMODULE executable = GetModuleHandleA(nullptr);
    if (executable == nullptr) {
        Log("[PluginLoader] [ERROR] Could not locate the game executable for GameFramework.\n");
        return TRUE;
    }

    const auto moduleBase = reinterpret_cast<uintptr_t>(executable);
    const auto* reference =
        reinterpret_cast<const BYTE*>(moduleBase + kGameFrameworkReferenceRva);
    MEMORY_BASIC_INFORMATION referenceInfo = {};
    if (VirtualQuery(reference, &referenceInfo, sizeof(referenceInfo)) == 0 ||
        referenceInfo.AllocationBase != executable ||
        referenceInfo.State != MEM_COMMIT ||
        (referenceInfo.Protect & PAGE_GUARD) != 0 ||
        !IsExecutableProtection(referenceInfo.Protect)) {
        Log("[PluginLoader] [ERROR] GameFramework reference is not executable memory.\n");
        return TRUE;
    }

    const auto referenceAddress = reinterpret_cast<uintptr_t>(reference);
    const auto referenceRegionStart =
        reinterpret_cast<uintptr_t>(referenceInfo.BaseAddress);
    if (referenceAddress < referenceRegionStart) {
        Log("[PluginLoader] [ERROR] GameFramework reference address is invalid.\n");
        return TRUE;
    }
    const auto referenceRegionOffset = referenceAddress - referenceRegionStart;
    if (referenceRegionOffset > referenceInfo.RegionSize ||
        referenceInfo.RegionSize - referenceRegionOffset <
            sizeof(kGameFrameworkReferenceSignature) ||
        std::memcmp(
            reference,
            kGameFrameworkReferenceSignature,
            sizeof(kGameFrameworkReferenceSignature)) != 0) {
        Log("[PluginLoader] [ERROR] GameFramework reference signature mismatch; symbol API unavailable.\n");
        return TRUE;
    }

    int32_t displacement = 0;
    std::memcpy(&displacement, reference + 3, sizeof(displacement));
    const auto globalAddress = static_cast<uintptr_t>(
        static_cast<intptr_t>(
            referenceAddress + sizeof(kGameFrameworkReferenceSignature)) +
        displacement);
    if (globalAddress != moduleBase + kGameFrameworkGlobalRva) {
        Log("[PluginLoader] [ERROR] GameFramework global address mismatch; symbol API unavailable.\n");
        return TRUE;
    }

    MEMORY_BASIC_INFORMATION globalInfo = {};
    if (VirtualQuery(
            reinterpret_cast<const void*>(globalAddress),
            &globalInfo,
            sizeof(globalInfo)) == 0 ||
        globalInfo.AllocationBase != executable ||
        globalInfo.State != MEM_COMMIT ||
        !IsReadableProtection(globalInfo.Protect)) {
        Log("[PluginLoader] [ERROR] GameFramework global is not readable memory.\n");
        return TRUE;
    }
    const auto globalRegionStart =
        reinterpret_cast<uintptr_t>(globalInfo.BaseAddress);
    if (globalAddress < globalRegionStart ||
        globalAddress - globalRegionStart > globalInfo.RegionSize ||
        globalInfo.RegionSize - (globalAddress - globalRegionStart) <
            sizeof(PVOID)) {
        Log("[PluginLoader] [ERROR] GameFramework global crosses a memory region boundary.\n");
        return TRUE;
    }

    g_gameFrameworkGlobal = reinterpret_cast<PVOID volatile*>(globalAddress);
    Log("[PluginLoader] Resolved theGameFramework global at %p.\n",
        reinterpret_cast<void*>(globalAddress));
    return TRUE;
}

} // namespace

GameFramework* GetGameFramework() {
    if (!InitOnceExecuteOnce(
            &g_gameFrameworkInitOnce,
            ResolveGameFrameworkGlobal,
            nullptr,
            nullptr)) {
        Log("[PluginLoader] [ERROR] Could not initialize theGameFramework symbol.\n");
        return nullptr;
    }
    if (g_gameFrameworkGlobal == nullptr) return nullptr;

    void* framework = InterlockedCompareExchangePointer(
        g_gameFrameworkGlobal,
        nullptr,
        nullptr);
    if (framework == nullptr) return nullptr;

    MEMORY_BASIC_INFORMATION frameworkInfo = {};
    if (VirtualQuery(framework, &frameworkInfo, sizeof(frameworkInfo)) == 0 ||
        frameworkInfo.State != MEM_COMMIT ||
        !IsReadableProtection(frameworkInfo.Protect)) {
        return nullptr;
    }
    return static_cast<GameFramework*>(framework);
}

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
