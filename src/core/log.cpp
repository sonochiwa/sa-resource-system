#include "core/log.h"

#include "core/module.h"
#include "version.h"

#include <windows.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>

namespace core {
namespace {

std::mutex g_logMutex;
std::atomic<HANDLE> g_logFile = INVALID_HANDLE_VALUE;
std::atomic<LogSink> g_logSink = nullptr;
std::atomic<uint32_t> g_mutedThread = 0;
std::atomic<uint32_t> g_mutedLines = 0;

void WriteRaw(HANDLE file, const char* text, size_t length) {
    DWORD written = 0;
    WriteFile(file, text, static_cast<DWORD>(length), &written, nullptr);
}

}  // namespace

void OpenLog(const wchar_t* fileName) {
    if constexpr (kDebugBuild) {
        std::lock_guard<std::mutex> lock(g_logMutex);
        if (g_logFile != INVALID_HANDLE_VALUE) {
            return;
        }
        const std::wstring path = SiblingPath(fileName);
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                  CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            return;
        }
        const char header[] = PLUGIN_NAME " v" PLUGIN_VERSION "\r\n";
        WriteRaw(file, header, sizeof(header) - 1);
        g_logFile = file;
    } else {
        static_cast<void>(fileName);
    }
}

void Log(const char* format, ...) {
    // Only an opened log is written, which in Release never happens.
    const LogSink sink = g_logSink;
    if (g_logFile == INVALID_HANDLE_VALUE && !sink) {
        return;
    }
    const uint32_t muted = g_mutedThread;
    if (muted != 0 && muted == GetCurrentThreadId()) {
        ++g_mutedLines;
        return;
    }

    char line[1024];
    va_list args;
    va_start(args, format);
    int length = vsnprintf(line, sizeof(line) - 2, format, args);
    va_end(args);
    if (length < 0) {
        return;
    }
    if (length > static_cast<int>(sizeof(line)) - 3) {
        length = static_cast<int>(sizeof(line)) - 3;
    }
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (sink) {
        line[length] = '\0';
        sink(line);
    }
    if (g_logFile == INVALID_HANDLE_VALUE) {
        return;
    }
    line[length++] = '\r';
    line[length++] = '\n';
    WriteRaw(g_logFile, line, static_cast<size_t>(length));
}

void SetMutedThread(uint32_t threadId) {
    g_mutedThread = threadId;
}

uint32_t TakeMutedLineCount() {
    return g_mutedLines.exchange(0);
}

void SetLogSink(LogSink sink) {
    g_logSink = sink;
}

}  // namespace core
