#include "native/store_files.h"

#include "core/file.h"
#include "core/module.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>

namespace native {
namespace {

constexpr size_t kStampDigits = 16;

// Splits "vehicles/infernus.txd.0123456789abcdef" into name and stamp.
bool ParseName(const std::string& relative, std::string& name, uint64_t& stamp) {
    const size_t dot = relative.find_last_of('.');
    if (dot == std::string::npos || relative.size() - dot - 1 != kStampDigits) {
        return false;
    }
    char* end = nullptr;
    stamp = std::strtoull(relative.c_str() + dot + 1, &end, 16);
    name = relative.substr(0, dot);
    return end == relative.c_str() + relative.size();
}

uint64_t FileTimeValue(const FILETIME& time) {
    return static_cast<uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime;
}

}  // namespace

void StoreFiles::Open(const std::wstring& root) {
    std::vector<std::wstring> extra;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        root_ = root;
        entries_.clear();
        List(root_, "", extra);
    }
    for (const std::wstring& path : extra) {
        DeleteFileW(path.c_str());
    }
}

bool StoreFiles::IsOpen() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !root_.empty();
}

bool StoreFiles::Find(const std::string& name, uint64_t stamp, StoredFile& file) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = entries_.find(name);
    if (found == entries_.end() || found->second.stamp != stamp) {
        return false;
    }
    file = {PathOf(name, stamp), found->second.size};
    return true;
}

bool StoreFiles::Write(const std::string& name, uint64_t stamp, const std::vector<uint8_t>& bytes,
                       StoredFile& file) {
    file = {PathOf(name, stamp), bytes.size()};
    if (!core::WriteWholeFile(file.path, bytes)) {
        return false;
    }
    FILETIME now = {};
    GetSystemTimeAsFileTime(&now);
    std::wstring replaced;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = entries_.find(name);
        if (found != entries_.end() && found->second.stamp != stamp) {
            replaced = PathOf(name, found->second.stamp);
        }
        entries_[name] = {stamp, bytes.size(), FileTimeValue(now)};
    }
    if (!replaced.empty()) {
        DeleteFileW(replaced.c_str());
    }
    return true;
}

std::wstring StoreFiles::PathOf(const std::string& name, uint64_t stamp) const {
    char suffix[kStampDigits + 2];
    std::snprintf(suffix, sizeof(suffix), ".%016llx", static_cast<unsigned long long>(stamp));
    std::wstring path = root_ + L"\\" + core::Widen(name) + core::Widen(suffix);
    std::replace(path.begin() + static_cast<std::ptrdiff_t>(root_.size()), path.end(), L'/',
                 L'\\');
    return path;
}

void StoreFiles::List(const std::wstring& directory, const std::string& prefix,
                      std::vector<std::wstring>& extra) {
    WIN32_FIND_DATAW data = {};
    const HANDLE find = FindFirstFileW((directory + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        const std::wstring leaf = data.cFileName;
        if (leaf == L"." || leaf == L"..") {
            continue;
        }
        const std::string relative = prefix + core::Narrow(leaf);
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            List(directory + L"\\" + leaf, relative + "/", extra);
            continue;
        }
        std::string name;
        Entry entry;
        if (!ParseName(relative, name, entry.stamp)) {
            continue;
        }
        entry.size = static_cast<uint64_t>(data.nFileSizeHigh) << 32 | data.nFileSizeLow;
        entry.writeTime = FileTimeValue(data.ftLastWriteTime);
        const auto [found, added] = entries_.emplace(name, entry);
        if (!added) {
            const bool newer = entry.writeTime > found->second.writeTime;
            extra.push_back(PathOf(name, newer ? found->second.stamp : entry.stamp));
            if (newer) {
                found->second = entry;
            }
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

}  // namespace native
