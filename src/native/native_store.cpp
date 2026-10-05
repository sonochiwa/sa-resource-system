#include "native/native_store.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "native/cache_claim.h"
#include "native/image_identity.h"
#include "vfs/virtual_image.h"

#include <windows.h>

#include <condition_variable>
#include <deque>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace native {
namespace {

// Raised whenever the layout of a file in the cache changes.
constexpr uint64_t kFormatVersion = 5;
constexpr wchar_t kFolder[] = L"\\native";
constexpr uint64_t kFnvOffset = 14695981039346656037ull;
constexpr uint64_t kFnvPrime = 1099511628211ull;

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

StoreFiles g_files;
std::mutex g_mutex;
std::condition_variable g_wake;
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

void Write(Job& job) {
    StoredFile file;
    if (g_files.Write(job.name, job.stamp, job.bytes, file) && job.streamingId >= 0) {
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
    const uint64_t identity = BuildIdentity();
    if (identity == 0) {
        core::Log("native: the plugin's own file cannot be read; nothing is built");
        return;
    }
    ClaimCache(cacheDirectory, identity, kFormatVersion);
    // Background mode lowers the thread's disk priority too, so the reads of
    // the start-up go first.
    std::thread([cacheDirectory] {
        SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
        DeleteStaleCaches(cacheDirectory);
    }).detach();
    g_files.Open(cacheDirectory + kFolder);
}

bool Find(const std::string& name, uint64_t stamp, StoredFile& file) {
    return g_files.Find(name, stamp, file);
}

bool Load(const std::string& name, uint64_t stamp, std::vector<uint8_t>& bytes) {
    StoredFile file;
    return Find(name, stamp, file) && core::ReadWholeFile(file.path, bytes);
}

void Save(const std::string& name, uint64_t stamp, std::vector<uint8_t> bytes,
          int32_t streamingId) {
    if (!g_files.IsOpen()) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_writerStarted) {
        std::thread(WriterLoop).detach();
        g_writerStarted = true;
    }
    g_jobs.push_back({name, stamp, std::move(bytes), streamingId});
    g_wake.notify_one();
}

bool SaveNow(const std::string& name, uint64_t stamp, const std::vector<uint8_t>& bytes,
             StoredFile& file) {
    return g_files.IsOpen() && g_files.Write(name, stamp, bytes, file);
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
