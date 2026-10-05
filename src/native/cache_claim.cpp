#include "native/cache_claim.h"

#include "core/file.h"
#include "core/log.h"

#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

namespace native {
namespace {

constexpr wchar_t kMarkerName[] = L"\\build.txt";
constexpr wchar_t kStalePrefix[] = L"stale-";
constexpr uint64_t kStaleAttempts = 1000;

struct Child {
    std::wstring name;
    DWORD attributes = 0;
};

std::vector<Child> Children(const std::wstring& directory) {
    std::vector<Child> children;
    WIN32_FIND_DATAW data = {};
    const HANDLE find = FindFirstFileW((directory + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) {
        return children;
    }
    do {
        const std::wstring name = data.cFileName;
        if (name != L"." && name != L"..") {
            children.push_back({name, data.dwFileAttributes});
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return children;
}

bool IsDirectory(const Child& child) {
    return (child.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool IsLink(const Child& child) {
    return (child.attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

bool IsStaleFolder(const Child& child) {
    return IsDirectory(child) &&
           _wcsnicmp(child.name.c_str(), kStalePrefix, std::wcslen(kStalePrefix)) == 0;
}

std::string MarkerText(uint64_t identity, uint64_t formatVersion) {
    char text[64] = {};
    std::snprintf(text, sizeof(text), "plugin build %016llx, cache format %llu\n",
                  static_cast<unsigned long long>(identity),
                  static_cast<unsigned long long>(formatVersion));
    return text;
}

bool MarkerCurrent(const std::wstring& marker, const std::string& text) {
    std::vector<uint8_t> bytes;
    return core::FileExists(marker) && core::ReadWholeFile(marker, bytes) &&
           std::string(bytes.begin(), bytes.end()) == text;
}

// Creates a new stale folder, named stale- and the system time (counted up
// past a folder of that name); empty when none can be created.
std::wstring CreateStaleFolder(const std::wstring& cacheDirectory) {
    FILETIME now = {};
    GetSystemTimeAsFileTime(&now);
    const uint64_t time = static_cast<uint64_t>(now.dwHighDateTime) << 32 | now.dwLowDateTime;
    for (uint64_t attempt = 0; attempt < kStaleAttempts; ++attempt) {
        wchar_t name[32] = {};
        std::swprintf(name, std::size(name), L"%ls%016llx", kStalePrefix,
                      static_cast<unsigned long long>(time + attempt));
        const std::wstring folder = cacheDirectory + L"\\" + name;
        if (CreateDirectoryW(folder.c_str(), nullptr)) {
            return folder;
        }
        if (GetLastError() != ERROR_ALREADY_EXISTS) {
            break;
        }
    }
    core::Log("native: no stale folder can be created in %ls (error %lu); the cache stays stale",
              cacheDirectory.c_str(), GetLastError());
    return {};
}

// Deletes what a directory holds and returns the number of files deleted. A
// link is removed itself; what it points to stays.
size_t DeleteContents(const std::wstring& directory) {
    size_t files = 0;
    for (const Child& child : Children(directory)) {
        const std::wstring path = directory + L"\\" + child.name;
        if ((child.attributes & FILE_ATTRIBUTE_READONLY) != 0) {
            SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        }
        if (!IsDirectory(child)) {
            files += DeleteFileW(path.c_str()) ? 1 : 0;
            continue;
        }
        if (!IsLink(child)) {
            files += DeleteContents(path);
        }
        RemoveDirectoryW(path.c_str());
    }
    return files;
}

}  // namespace

bool ClaimCache(const std::wstring& cacheDirectory, uint64_t identity, uint64_t formatVersion) {
    const std::wstring marker = cacheDirectory + kMarkerName;
    const std::string text = MarkerText(identity, formatVersion);
    if (MarkerCurrent(marker, text)) {
        return true;
    }
    CreateDirectoryW(cacheDirectory.c_str(), nullptr);
    std::vector<Child> entries;
    for (const Child& child : Children(cacheDirectory)) {
        if (!IsStaleFolder(child)) {
            entries.push_back(child);
        }
    }
    if (!entries.empty()) {
        const std::wstring stale = CreateStaleFolder(cacheDirectory);
        if (stale.empty()) {
            return false;
        }
        size_t moved = 0;
        for (const Child& entry : entries) {
            const std::wstring from = cacheDirectory + L"\\" + entry.name;
            if (MoveFileExW(from.c_str(), (stale + L"\\" + entry.name).c_str(), 0)) {
                ++moved;
            } else {
                core::Log("native: %ls cannot be moved aside (error %lu)", from.c_str(),
                          GetLastError());
            }
        }
        core::Log("native: %u entries of another build's cache moved to %ls",
                  static_cast<unsigned>(moved), stale.c_str());
        if (moved != entries.size()) {
            return false;
        }
    }
    return core::WriteWholeFile(marker, std::vector<uint8_t>(text.begin(), text.end()));
}

void DeleteStaleCaches(const std::wstring& cacheDirectory) {
    for (const Child& child : Children(cacheDirectory)) {
        if (!IsStaleFolder(child)) {
            continue;
        }
        const std::wstring path = cacheDirectory + L"\\" + child.name;
        const DWORD start = GetTickCount();
        const size_t files = IsLink(child) ? 0 : DeleteContents(path);
        const bool removed = RemoveDirectoryW(path.c_str()) != FALSE;
        core::Log("native: %u files of %ls deleted in %lu ms%s", static_cast<unsigned>(files),
                  path.c_str(), GetTickCount() - start, removed ? "" : "; some remain");
    }
}

}  // namespace native
