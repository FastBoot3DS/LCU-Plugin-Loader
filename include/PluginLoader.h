#pragma once
#include <string>

namespace PluginLoader {

// Discovers and loads all mod plugins.
// Scans:
//   1. plugins/<PluginFolder>/ (manifest entry DLL, or all DLLs for legacy plugins)
//   2. plugins/*.dll (for standalone loose plugins)
// Validates optional plugin.json manifests and calls PluginInitV2() or the
// legacy PluginInit()/ModInit() hook when exported.
void LoadPlugins();

} // namespace PluginLoader
