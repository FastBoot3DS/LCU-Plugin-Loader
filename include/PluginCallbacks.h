#pragma once

#include "PluginAPI.h"
#include <string>
#include <windows.h>

namespace PluginLoader {
namespace Internal {

void RegisterPluginCallbacks(HMODULE module, const std::string& pluginName);
void InstallPluginCallbacksHook();
GameFramework* GetGameFramework();

} // namespace Internal
} // namespace PluginLoader
