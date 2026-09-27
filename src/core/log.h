#pragma once

namespace core {

// A Release build compiled with RESOURCESYSTEM_PROFILE defined (through the
// CL environment variable) keeps the log and the autotests, so the
// performance test measures optimised code.
#if defined(_DEBUG) || defined(RESOURCESYSTEM_PROFILE)
constexpr bool kDebugBuild = true;
#else
constexpr bool kDebugBuild = false;
#endif

// Creates the log file next to the plugin, truncating an old one, and writes
// the product line. Only the Debug build writes a log; in Release this and
// Log() do nothing.
void OpenLog(const wchar_t* fileName);

// Appends one printf-style line. Safe to call from any thread.
void Log(const char* format, ...);

}  // namespace core
