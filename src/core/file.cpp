#include "core/file.h"

#include "core/log.h"
#include "core/module.h"

#include <windows.h>

namespace core {
namespace {

constexpr LONGLONG kMaxFileSize = 256LL << 20;

std::vector<std::wstring> List(const std::wstring& directory, const wchar_t* pattern,
                               bool wantDirectories) {
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW data = {};
    const std::wstring query = directory + L"\\" + pattern;
    HANDLE find = FindFirstFileW(query.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) {
        return names;
    }
    do {
        const bool isDirectory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        const std::wstring name = data.cFileName;
        if (name == L"." || name == L".." || isDirectory != wantDirectories) {
            continue;
        }
        names.push_back(name);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return names;
}

bool CreateDirectories(const std::wstring& directory) {
    if (directory.empty() || GetFileAttributesW(directory.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    const size_t separator = directory.find_last_of(L"\\/");
    if (separator != std::wstring::npos && !CreateDirectories(directory.substr(0, separator))) {
        return false;
    }
    return CreateDirectoryW(directory.c_str(), nullptr) != FALSE ||
           GetLastError() == ERROR_ALREADY_EXISTS;
}

}  // namespace

bool ReadWholeFile(const std::wstring& path, std::vector<uint8_t>& contents) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        Log("cannot open %s (error %lu)", Narrow(path).c_str(), GetLastError());
        return false;
    }

    LARGE_INTEGER size = {};
    bool ok = GetFileSizeEx(file, &size) != FALSE && size.QuadPart <= kMaxFileSize;
    if (ok) {
        contents.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        ok = contents.empty() ||
             (ReadFile(file, contents.data(), static_cast<DWORD>(contents.size()), &read,
                       nullptr) != FALSE &&
              read == contents.size());
    }
    if (!ok) {
        Log("cannot read %s (error %lu)", Narrow(path).c_str(), GetLastError());
    }
    CloseHandle(file);
    return ok;
}

bool FileExists(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool WriteWholeFile(const std::wstring& path, const std::vector<uint8_t>& contents) {
    const size_t separator = path.find_last_of(L"\\/");
    if (separator != std::wstring::npos && !CreateDirectories(path.substr(0, separator))) {
        Log("cannot create the directory of %s (error %lu)", Narrow(path).c_str(),
            GetLastError());
        return false;
    }
    const std::wstring temporary =
        path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        Log("cannot create %s (error %lu)", Narrow(temporary).c_str(), GetLastError());
        return false;
    }
    DWORD written = 0;
    bool ok = contents.empty() ||
              (WriteFile(file, contents.data(), static_cast<DWORD>(contents.size()), &written,
                         nullptr) != FALSE &&
               written == contents.size());
    CloseHandle(file);
    ok = ok && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
    if (!ok) {
        Log("cannot write %s (error %lu)", Narrow(path).c_str(), GetLastError());
        DeleteFileW(temporary.c_str());
    }
    return ok;
}

std::vector<std::wstring> ListSubdirectories(const std::wstring& directory) {
    return List(directory, L"*", true);
}

std::vector<std::wstring> ListFiles(const std::wstring& directory, const wchar_t* pattern) {
    return List(directory, pattern, false);
}

}  // namespace core
