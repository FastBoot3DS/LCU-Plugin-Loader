#pragma once

#include <string>
#include <windows.h>

namespace PluginLoader {
namespace Internal {

void RegisterPluginCallbacks(HMODULE module, const std::string& pluginName);
void InstallPluginCallbacksHook();

} // namespace Internal
} // namespace PluginLoader
