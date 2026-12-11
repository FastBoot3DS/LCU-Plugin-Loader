#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum PluginLogLevel {
    PLUGIN_LOG_DEBUG = 0,
    PLUGIN_LOG_INFO = 1,
    PLUGIN_LOG_WARNING = 2,
    PLUGIN_LOG_ERROR = 3
} PluginLogLevel;

typedef void (*PluginLogCallback)(
    void* loggerContext,
    PluginLogLevel level,
    const char* format,
    ...);

typedef struct GameFramework GameFramework;
typedef GameFramework* (*PluginGetGameFrameworkCallback)(void);
typedef struct LegoCityGame LegoCityGame;
typedef LegoCityGame* (*PluginGetLegoGameCallback)(void);

typedef struct PluginLoaderAPI {
    uint32_t version;
    const char* pluginId;
    const char* pluginName;
    void* loggerContext;
    PluginLogCallback log;
} PluginLoaderAPI;

typedef struct PluginGameAPI {
    uint32_t version;
    PluginGetGameFrameworkCallback getGameFramework;
    PluginGetLegoGameCallback getLegoGame;
} PluginGameAPI;

#ifdef __cplusplus
}
#endif
