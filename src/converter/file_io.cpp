#include "converter/file_io.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <system_error>

namespace {

std::atomic<unsigned long long> g_temporaryId{0};

#if defined(RESOURCESYSTEM_TESTS)
void (*g_writeCheckpoint)() = nullptr;
#endif

std::string DescribeErrno(int code) {
    char buffer[128];
    strerror_s(buffer, sizeof(buffer), code);
    return buffer;
}

HANDLE CreateTemporary(const std::filesystem::path& path, std::filesystem::path& temporary,
                       std::string& error) {
    for (int attempt = 0; attempt < 32; ++attempt) {
        temporary = path.native() + L".rs-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                    std::to_wstring(g_temporaryId.fetch_add(1)) + L".tmp";
        HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) {
            return file;
        }
        const DWORD code = GetLastError();
        if (code != ERROR_FILE_EXISTS && code != ERROR_ALREADY_EXISTS) {
            error = "cannot create temporary file for " + PathToUtf8(path) + " (error " +
                    std::to_string(code) + ")";
            return INVALID_HANDLE_VALUE;
        }
    }
    error = "cannot create a unique temporary file for " + PathToUtf8(path);
    return INVALID_HANDLE_VALUE;
}

bool WriteComplete(HANDLE file, const void* data, size_t size, DWORD& code) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    for (size_t offset = 0; offset < size;) {
        const DWORD chunk = static_cast<DWORD>((std::min)(size - offset, size_t{1} << 20));
        DWORD written = 0;
        if (!WriteFile(file, bytes + offset, chunk, &written, nullptr)) {
            code = GetLastError();
            return false;
        }
        if (written != chunk) {
            code = ERROR_WRITE_FAULT;
            return false;
        }
        offset += written;
#if defined(RESOURCESYSTEM_TESTS)
        if (g_writeCheckpoint) {
            g_writeCheckpoint();
        }
#endif
    }
    if (!FlushFileBuffers(file)) {
        code = GetLastError();
        return false;
    }
    return true;
}

}

#if defined(RESOURCESYSTEM_TESTS)
void SetFileWriteCheckpointForTest(void (*checkpoint)()) {
    g_writeCheckpoint = checkpoint;
}
#endif

std::string PathToUtf8(const std::filesystem::path& path) {
    return path.u8string();
}

bool ReadFileBytes(const std::filesystem::path& path, std::vector<uint8_t>& bytes,
                   std::string& error) {
    FILE* file = nullptr;
    const errno_t openResult = _wfopen_s(&file, path.c_str(), L"rb");
    if (openResult != 0 || file == nullptr) {
        error = "cannot open " + PathToUtf8(path) + ": " + DescribeErrno(openResult);
        return false;
    }
    _fseeki64(file, 0, SEEK_END);
    const long long size = _ftelli64(file);
    _fseeki64(file, 0, SEEK_SET);
    if (size < 0) {
        std::fclose(file);
        error = "cannot determine the size of " + PathToUtf8(path);
        return false;
    }
    bytes.resize(static_cast<size_t>(size));
    const size_t read = bytes.empty() ? 0 : std::fread(bytes.data(), 1, bytes.size(), file);
    std::fclose(file);
    if (read != bytes.size()) {
        error = "short read from " + PathToUtf8(path);
        return false;
    }
    return true;
}

bool ReadFileLines(const std::filesystem::path& path, std::vector<std::string>& lines,
                   std::string& error) {
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes, error)) {
        return false;
    }
    std::string current;
    for (uint8_t byte : bytes) {
        if (byte == '\n') {
            lines.push_back(current);
            current.clear();
        } else {
            current.push_back(static_cast<char>(byte));
        }
    }
    if (!current.empty()) {
        lines.push_back(current);
    }
    return true;
}

bool WriteFileBytes(const std::filesystem::path& path, const void* data, size_t size,
                    std::string& error) {
    std::filesystem::path temporary;
    HANDLE file = CreateTemporary(path, temporary, error);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD code = ERROR_SUCCESS;
    bool ok = WriteComplete(file, data, size, code);
    if (!CloseHandle(file) && ok) {
        code = GetLastError();
        ok = false;
    }
    if (ok && !MoveFileExW(temporary.c_str(), path.c_str(),
                           MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        code = GetLastError();
        ok = false;
    }
    if (!ok) {
        error = "cannot replace " + PathToUtf8(path) + " (error " + std::to_string(code) + ")";
        if (!DeleteFileW(temporary.c_str())) {
            const DWORD cleanupCode = GetLastError();
            error += "; cannot remove temporary file " + PathToUtf8(temporary) + " (error " +
                     std::to_string(cleanupCode) + ")";
        }
    }
    return ok;
}

bool WriteFileText(const std::filesystem::path& path, std::string_view text, std::string& error) {
    return WriteFileBytes(path, text.data(), text.size(), error);
}

bool MakeDirectories(const std::filesystem::path& directory, std::string& error) {
    std::error_code code;
    std::filesystem::create_directories(directory, code);
    if (code) {
        error = "cannot create " + PathToUtf8(directory) + ": " + code.message();
        return false;
    }
    return true;
}
