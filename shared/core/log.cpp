// log.cpp: see log.h.

#include "log.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {

constexpr long kMaxLogFileBytes = 1 << 20;   // stop writing the file past 1 MB

LogLevel initialLevel() {
    const char* env = std::getenv("DROPOCALYPSE_LOG");
    if (env && (std::strcmp(env, "debug") == 0 || std::strcmp(env, "DEBUG") == 0)) return LogLevel::Debug;
    return LogLevel::Info;
}

std::atomic<int> gLevel{(int)initialLevel()};
std::mutex gMutex;
std::FILE* gFile = nullptr;
long gFileBytes = 0;
void (*gSink)(LogLevel, const char*) = nullptr;

const char* levelName(LogLevel level) {
    switch (level) {
    case LogLevel::Debug: return "debug";
    case LogLevel::Info: return "info";
    case LogLevel::Warning: return "warning";
    case LogLevel::Error: return "error";
    }
    return "?";
}

}  // namespace

void setLogLevel(LogLevel level) { gLevel.store((int)level); }
LogLevel logLevel() { return (LogLevel)gLevel.load(); }

bool setLogFile(const std::string& path) {
    std::lock_guard<std::mutex> lock(gMutex);
    if (gFile) std::fclose(gFile);
    gFile = nullptr;
    gFileBytes = 0;
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring wide(n > 0 ? n : 1, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wide[0], n);
    if (_wfopen_s(&gFile, wide.c_str(), L"wb") != 0) gFile = nullptr;
#else
    gFile = std::fopen(path.c_str(), "wb");
#endif
    return gFile != nullptr;
}

void closeLogFile() {
    std::lock_guard<std::mutex> lock(gMutex);
    if (gFile) std::fclose(gFile);
    gFile = nullptr;
}

void setLogSink(void (*sink)(LogLevel, const char* line)) {
    std::lock_guard<std::mutex> lock(gMutex);
    gSink = sink;
}

void logMessage(LogLevel level, const char* fmt, ...) {
    if ((int)level < gLevel.load(std::memory_order_relaxed)) return;

    char text[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof text, fmt, args);
    va_end(args);

    std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char line[1100];
    int len = std::snprintf(line, sizeof line, "%02d:%02d:%02d [%s] %s\n", local.tm_hour, local.tm_min,
                            local.tm_sec, levelName(level), text);
    if (len < 0) return;
    if (len >= (int)sizeof line) len = (int)sizeof line - 1;

    std::lock_guard<std::mutex> lock(gMutex);
    std::fwrite(line, 1, (size_t)len, stderr);
#ifdef _WIN32
    OutputDebugStringA(line);
#endif
    if (gFile && gFileBytes < kMaxLogFileBytes) {
        std::fwrite(line, 1, (size_t)len, gFile);
        std::fflush(gFile);
        gFileBytes += len;
    }
    if (gSink) gSink(level, line);
}
