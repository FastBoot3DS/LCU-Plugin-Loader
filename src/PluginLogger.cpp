#include "PluginLogger.h"

#include "PluginAPI.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace PluginLoader {
namespace Internal {
namespace {

struct PluginLoggerContext {
    std::string id;
    std::string name;
    std::string logPath;
};

std::vector<std::unique_ptr<PluginLoggerContext> > g_pluginLoggers;
SRWLOCK g_pluginLogLock = SRWLOCK_INIT;

void WritePluginLogTimestamp(FILE* file) {
    SYSTEMTIME timestamp = {};
    GetLocalTime(&timestamp);
    std::fprintf(
        file,
        "[%04u-%02u-%02u %02u:%02u:%02u.%03u] ",
        static_cast<unsigned int>(timestamp.wYear),
        static_cast<unsigned int>(timestamp.wMonth),
        static_cast<unsigned int>(timestamp.wDay),
        static_cast<unsigned int>(timestamp.wHour),
        static_cast<unsigned int>(timestamp.wMinute),
        static_cast<unsigned int>(timestamp.wSecond),
        static_cast<unsigned int>(timestamp.wMilliseconds));
}

bool EnsurePluginLogDirectory(const std::string& path) {
    if (CreateDirectoryA(path.c_str(), NULL)) return true;
    const DWORD error = GetLastError();
    if (error == ERROR_ALREADY_EXISTS) {
        const DWORD attributes = GetFileAttributesA(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES &&
            (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }
    return false;
}

void PluginLogToFile(
    void* loggerContext,
    PluginLogLevel level,
    const char* format,
    ...)
{
    if (loggerContext == NULL || format == NULL) return;
    const PluginLoggerContext* context =
        static_cast<const PluginLoggerContext*>(loggerContext);

    char message[2048];
    va_list args;
    va_start(args, format);
    const int length = std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    if (length < 0) {
        OutputDebugStringA("[PluginLoader] Plugin log formatting failed.\n");
        return;
    }
    message[sizeof(message) - 1] = '\0';

    const char* levelName = "INFO";
    switch (level) {
    case PLUGIN_LOG_DEBUG: levelName = "DEBUG"; break;
    case PLUGIN_LOG_INFO: levelName = "INFO"; break;
    case PLUGIN_LOG_WARNING: levelName = "WARNING"; break;
    case PLUGIN_LOG_ERROR: levelName = "ERROR"; break;
    default: levelName = "UNKNOWN"; break;
    }

    AcquireSRWLockExclusive(&g_pluginLogLock);
    FILE* file = std::fopen(context->logPath.c_str(), "a");
    if (file != NULL) {
        WritePluginLogTimestamp(file);
        std::fprintf(file, "[%s] ", levelName);
        std::fputs(message, file);
        const size_t messageLength = std::strlen(message);
        if (messageLength == 0 || message[messageLength - 1] != '\n') {
            std::fputc('\n', file);
        }
        std::fclose(file);
    } else {
        OutputDebugStringA("[PluginLoader] Could not open a plugin log file.\n");
    }
    ReleaseSRWLockExclusive(&g_pluginLogLock);
}

} // namespace

bool InitializePluginLogger(
    const std::string& id,
    const std::string& name,
    const std::string& pluginFolder,
    PluginLoaderAPI& api,
    std::string& logsDirectory)
{
    logsDirectory = pluginFolder + "\\logs";
    if (!EnsurePluginLogDirectory(logsDirectory)) return false;

    PluginLoggerContext* context = new PluginLoggerContext();
    context->id = id;
    context->name = name;
    context->logPath = logsDirectory + "\\" + id + ".log";
    api.version = 1;
    api.pluginId = context->id.c_str();
    api.pluginName = context->name.c_str();
    api.loggerContext = context;
    api.log = PluginLogToFile;
    return true;
}

void RetainPluginLogger(void* loggerContext) {
    g_pluginLoggers.push_back(
        std::unique_ptr<PluginLoggerContext>(
            static_cast<PluginLoggerContext*>(loggerContext)));
}

void DiscardPluginLogger(void* loggerContext) {
    delete static_cast<PluginLoggerContext*>(loggerContext);
}

} // namespace Internal
} // namespace PluginLoader
