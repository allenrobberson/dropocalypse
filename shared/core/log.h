// log.h: a small logger for the Windows and Linux apps.
//
//   logInfo("audio: listening to %s", name.c_str());
//
// Each line gets a time and a level and goes to stderr, to the debugger on Windows
// (OutputDebugString, shown by DebugView or Visual Studio), and to a log file once setLogFile()
// has been called (the app keeps the last run's log beside its settings, so a user can send it
// with a bug report). Debug lines are dropped unless the DROPOCALYPSE_LOG environment variable
// is set to "debug" or setLogLevel(LogLevel::Debug) is called.
//
// Log events (a device opened, an error, a setting loaded), never something per frame or per
// audio block: the audio thread must never wait on a file write.
#pragma once

#include <string>

enum class LogLevel { Debug = 0, Info = 1, Warning = 2, Error = 3 };

void setLogLevel(LogLevel level);
LogLevel logLevel();

/// Starts writing to `path` (UTF-8), replacing what was there. Returns false if it can't be opened;
/// logging then continues to stderr / the debugger only.
bool setLogFile(const std::string& path);
void closeLogFile();

#if defined(__GNUC__) || defined(__clang__)
#define DROPO_PRINTF(fmt, args) __attribute__((format(printf, fmt, args)))
#else
#define DROPO_PRINTF(fmt, args)
#endif

void logMessage(LogLevel level, const char* fmt, ...) DROPO_PRINTF(2, 3);

/// For tests: every line that passes the level filter is also handed to `sink` (nullptr = none).
void setLogSink(void (*sink)(LogLevel, const char* line));

#define logDebug(...) logMessage(LogLevel::Debug, __VA_ARGS__)
#define logInfo(...) logMessage(LogLevel::Info, __VA_ARGS__)
#define logWarning(...) logMessage(LogLevel::Warning, __VA_ARGS__)
#define logError(...) logMessage(LogLevel::Error, __VA_ARGS__)
