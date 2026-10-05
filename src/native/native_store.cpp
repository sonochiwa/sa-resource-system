#include "native/native_store.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "native/image_identity.h"
#include "vfs/virtual_image.h"

#include <windows.h>

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace native {
namespace {

// Raised whenever the layout of a native file changes.
constexpr uint64_t kFormatVersion = 5;
constexpr wchar_t kFolder[] = L"\\native";
constexpr uint64_t kFnvOffset = 14695981039346656037ull;
constexpr uint64_t kFnvPrime = 1099511628211ull;
constexpr size_t kStampDigits = 16;

struct Entry {
    uint64_t stamp = 0;
    uint64_t size = 0;
    uint64_t writeTime = 0;
};

struct Job {
    std::string name;
    uint64_t stamp = 0;
    std::vector<uint8_t> bytes;
    int32_t streamingId = -1;
};

struct Saved {
    int32_t streamingId;
    std::wstring path;
    uint64_t size;
};

std::mutex g_mutex;
std::condition_variable g_wake;
std::wstring g_root;
std::map<std::string, std::vector<Entry>> g_entries;
std::deque<Job> g_jobs;
std::vector<Saved> g_saved;
// Per resource: the targets of its copies, the copy it builds from and the
// model it moves with.
struct Targets {
    std::vector<Target> copies;
    size_t current = 0;
    int32_t owner = -1;
};
std::map<int32_t, Targets> g_targets;
constexpr char kFailedSuffix[] = ".failed";
bool g_writerStarted = false;

// The plugin build's identity (native/image_identity.h), read once from the
// plugin's file: the loaded image is relocated and its data changes. 0 when
// the file cannot be read; the store then stays closed.
uint64_t BuildIdentity() {
    static const uint64_t identity = [] {
        wchar_t path[MAX_PATH] = {};
        const DWORD length = GetModuleFileNameW(core::SelfModule(), path, MAX_PATH);
        std::vector<uint8_t> bytes;
        return length != 0 && length < MAX_PATH && core::ReadWholeFile(path, bytes)
                   ? ImageIdentity(bytes.data(), bytes.size())
                   : uint64_t{0};
    }();
    return identity;
}

std::wstring PathOf(const std::string& name, uint64_t stamp) {
    char suffix[kStampDigits + 2];
    std::snprintf(suffix, sizeof(suffix), ".%016llx", static_cast<unsigned long long>(stamp));
    std::wstring path = g_root + L"\\" + core::Widen(name) + core::Widen(suffix);
    std::replace(path.begin() + static_cast<std::ptrdiff_t>(g_root.size()), path.end(), L'/',
                 L'\\');
    return path;
}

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

void ListDirectory(const std::wstring& directory, const std::string& prefix) {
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
            ListDirectory(directory + L"\\" + leaf, relative + "/");
            continue;
        }
        std::string name;
        Entry entry;
        if (ParseName(relative, name, entry.stamp)) {
            entry.size = static_cast<uint64_t>(data.nFileSizeHigh) << 32 | data.nFileSizeLow;
            entry.writeTime = static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32 |
                              data.ftLastWriteTime.dwLowDateTime;
            g_entries[name].push_back(entry);
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

// Keeps the new stamp and the newest older one of a name; deletes the rest.
void Record(const std::string& name, const Entry& added) {
    std::vector<Entry> removed;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::vector<Entry>& entries = g_entries[name];
        entries.erase(std::remove_if(entries.begin(), entries.end(),
                                     [&added](const Entry& e) { return e.stamp == added.stamp; }),
                      entries.end());
        std::sort(entries.begin(), entries.end(),
                  [](const Entry& a, const Entry& b) { return a.writeTime > b.writeTime; });
        if (entries.size() > 1) {
            removed.assign(entries.begin() + 1, entries.end());
            entries.resize(1);
        }
        entries.push_back(added);
    }
    for (const Entry& entry : removed) {
        DeleteFileW(PathOf(name, entry.stamp).c_str());
    }
}

bool WriteEntry(const std::string& name, uint64_t stamp, const std::vector<uint8_t>& bytes,
                StoredFile& file) {
    file = {PathOf(name, stamp), bytes.size()};
    if (!core::WriteWholeFile(file.path, bytes)) {
        return false;
    }
    FILETIME now = {};
    GetSystemTimeAsFileTime(&now);
    Entry entry;
    entry.stamp = stamp;
    entry.size = bytes.size();
    entry.writeTime = static_cast<uint64_t>(now.dwHighDateTime) << 32 | now.dwLowDateTime;
    Record(name, entry);
    return true;
}

void Write(Job& job) {
    StoredFile file;
    if (WriteEntry(job.name, job.stamp, job.bytes, file) && job.streamingId >= 0) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_saved.push_back({job.streamingId, file.path, file.size});
    }
}

void WriterLoop() {
    while (true) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(g_mutex);
            g_wake.wait(lock, [] { return !g_jobs.empty(); });
            job = std::move(g_jobs.front());
            g_jobs.pop_front();
        }
        Write(job);
    }
}

}  // namespace

Stamp::Stamp(std::string_view purpose) : value_(kFnvOffset) {
    Add(BuildIdentity()).Add(kFormatVersion).Add(purpose);
}

Stamp& Stamp::Add(std::string_view text) {
    for (const char c : text) {
        value_ = (value_ ^ static_cast<uint8_t>(c)) * kFnvPrime;
    }
    return Add(static_cast<uint64_t>(text.size()));
}

Stamp& Stamp::Add(uint64_t value) {
    for (int i = 0; i < 8; ++i) {
        value_ = (value_ ^ (value & 0xFF)) * kFnvPrime;
        value >>= 8;
    }
    return *this;
}

void OpenStore(const std::wstring& cacheDirectory) {
    if (BuildIdentity() == 0) {
        core::Log("native: the plugin's own file cannot be read; nothing is built");
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_root = cacheDirectory + kFolder;
    g_entries.clear();
    ListDirectory(g_root, "");
}

bool Find(const std::string& name, uint64_t stamp, StoredFile& file) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto found = g_entries.find(name);
    if (found == g_entries.end()) {
        return false;
    }
    for (const Entry& entry : found->second) {
        if (entry.stamp == stamp) {
            file = {PathOf(name, stamp), entry.size};
            return true;
        }
    }
    return false;
}

bool Load(const std::string& name, uint64_t stamp, std::vector<uint8_t>& bytes) {
    StoredFile file;
    return Find(name, stamp, file) && core::ReadWholeFile(file.path, bytes);
}

void Save(const std::string& name, uint64_t stamp, std::vector<uint8_t> bytes,
          int32_t streamingId) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_root.empty()) {
        return;
    }
    if (!g_writerStarted) {
        std::thread(WriterLoop).detach();
        g_writerStarted = true;
    }
    g_jobs.push_back({name, stamp, std::move(bytes), streamingId});
    g_wake.notify_one();
}

bool SaveNow(const std::string& name, uint64_t stamp, const std::vector<uint8_t>& bytes,
             StoredFile& file) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_root.empty()) {
            return false;
        }
    }
    return WriteEntry(name, stamp, bytes, file);
}

void SetTarget(int32_t streamingId, const std::string& name, uint64_t stamp) {
    SetTargets(streamingId, {{name, stamp}});
}

void SetTargets(int32_t streamingId, std::vector<Target> copies, int32_t owner) {
    if (copies.empty()) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_targets.emplace(streamingId, Targets{std::move(copies), 0, owner});
}

void FailTarget(int32_t streamingId) {
    Target failed;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        const auto found = g_targets.find(streamingId);
        if (found == g_targets.end()) {
            return;
        }
        failed = found->second.copies[found->second.current];
        const int32_t owner = found->second.owner;
        for (auto it = g_targets.begin(); it != g_targets.end();) {
            Targets& targets = it->second;
            const bool moves = owner >= 0 ? targets.owner == owner : it->first == streamingId;
            it = moves && ++targets.current == targets.copies.size() ? g_targets.erase(it)
                                                                     : std::next(it);
        }
    }
    MarkFailed(failed);
}

void MarkFailed(const Target& target) {
    Save(target.name + kFailedSuffix, target.stamp, {0});
}

bool Failed(const Target& target) {
    StoredFile file;
    return Find(target.name + kFailedSuffix, target.stamp, file);
}

bool SaveTarget(int32_t streamingId, std::vector<uint8_t> bytes, const Target* expected) {
    Target target;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        const auto found = g_targets.find(streamingId);
        if (found == g_targets.end()) {
            return false;
        }
        target = found->second.copies[found->second.current];
    }
    if (expected && (expected->name != target.name || expected->stamp != target.stamp)) {
        return false;
    }
    Save(target.name, target.stamp, std::move(bytes), streamingId);
    return true;
}

std::vector<std::pair<int32_t, Target>> TargetsWithoutFile() {
    std::map<int32_t, Target> targets;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (const auto& [streamingId, copies] : g_targets) {
            targets[streamingId] = copies.copies[copies.current];
        }
    }
    std::vector<std::pair<int32_t, Target>> missing;
    for (const auto& [streamingId, target] : targets) {
        StoredFile file;
        if (!Find(target.name, target.stamp, file)) {
            missing.emplace_back(streamingId, target);
        }
    }
    return missing;
}

void ApplySaved() {
    std::vector<Saved> saved;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_saved.empty()) {
            return;
        }
        saved.swap(g_saved);
    }
    std::vector<Saved> later;
    for (Saved& item : saved) {
        if (!vfs::RebindFile(item.streamingId, item.path, item.size)) {
            later.push_back(std::move(item));
        }
    }
    if (!later.empty()) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_saved.insert(g_saved.end(), later.begin(), later.end());
    }
}

}  // namespace native
