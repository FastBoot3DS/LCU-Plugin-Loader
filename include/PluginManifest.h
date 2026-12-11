#pragma once

#include <string>

namespace PluginLoader {
namespace Internal {

struct PluginManifest {
    std::string id;
    std::string name;
    std::string version;
    std::string author;
    std::string description;
    std::string repository;
    std::string entryDll;
};

bool EndsWithIgnoreCase(const std::string& str, const std::string& suffix);
bool ReadPluginManifest(
    const std::string& manifestPath,
    PluginManifest& manifest,
    std::string& error);

} // namespace Internal
} // namespace PluginLoader
