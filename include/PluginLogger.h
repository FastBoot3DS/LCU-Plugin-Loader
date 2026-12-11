#pragma once

#include <string>

struct PluginLoaderAPI;

namespace PluginLoader {
namespace Internal {

bool InitializePluginLogger(
    const std::string& id,
    const std::string& name,
    const std::string& pluginFolder,
    PluginLoaderAPI& api,
    std::string& logsDirectory);
void RetainPluginLogger(void* loggerContext);
void DiscardPluginLogger(void* loggerContext);

} // namespace Internal
} // namespace PluginLoader
