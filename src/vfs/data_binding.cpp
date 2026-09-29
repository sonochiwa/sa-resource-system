#include "vfs/data_binding.h"

#include "collision/collision_cache.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/loader_addresses.h"
#include "vfs/logical_path.h"
#include "vfs/virtual_image.h"

#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace vfs {
namespace {

constexpr char kOrderFile[] = "maps/streaming.json";
constexpr int32_t kPathNodeFiles = 64;

using NameFunction = int32_t(__cdecl*)(const char*);
using RegisterScriptFunction = int32_t(__thiscall*)(void*, const char*);

NameFunction g_addColSlot = nullptr;
std::map<std::string, int32_t> g_colSlots;

int32_t __cdecl AddColSlotHook(const char* name) {
    const int32_t slot = g_addColSlot(name);
    g_colSlots[PathKey(name)] = slot;
    return slot;
}

std::string Extension(const std::string& path) {
    const std::string_view name = LastSegment(path);
    const size_t dot = name.rfind('.');
    return dot == std::string_view::npos ? std::string() : PathKey(name.substr(dot + 1));
}

std::string Stem(const std::string& path) {
    const std::string_view name = LastSegment(path);
    return std::string(name.substr(0, name.rfind('.')));
}

class Binder {
public:
    Binder(DataBindingCounts& counts, const registry::Content& content)
        : counts_(counts), content_(content) {}

    void Bind(const FileEntry& file) {
        const std::string extension = Extension(file.path);
        const std::string stem = Stem(file.path);
        int32_t id = -1;
        size_t* counter = nullptr;
        std::wstring physical = file.physical;
        uint64_t size = file.size;
        if (extension == "ipl") {
            id = IplId(stem);
            counter = &counts_.ipls;
        } else if (extension == "dat") {
            int node = -1;
            if (std::sscanf(stem.c_str(), "nodes%d", &node) == 1 && node >= 0 &&
                node < kPathNodeFiles) {
                id = game::kDatBase + node;
            }
            counter = &counts_.paths;
        } else if (extension == "col" && g_addColSlot) {
            auto found = g_colSlots.find(PathKey(stem));
            const int32_t slot =
                found != g_colSlots.end() ? found->second : AddColSlotHook(stem.c_str());
            id = slot >= 0 ? game::kColBase + slot : -1;
            counter = &counts_.collisions;
            const collision::ArchiveFile archive = collision::ResolveArchive(content_, file);
            physical = archive.path;
            size = archive.size;
        } else if (extension == "rrr") {
            id = game::kRrrBase +
                 reinterpret_cast<NameFunction>(game::kRegisterRecordingFile.address)(stem.c_str());
            counter = &counts_.recordings;
        } else if (extension == "scm") {
            id = game::kScmBase +
                 reinterpret_cast<RegisterScriptFunction>(game::kRegisterScript.address)(
                     reinterpret_cast<void*>(game::kStreamedScripts), stem.c_str());
            counter = &counts_.scripts;
        }
        if (id >= 0 && counter && BindFile(id, physical, size) != 0) {
            ++*counter;
        }
    }

private:
    static int32_t IplId(const std::string& stem) {
        int32_t slot = reinterpret_cast<NameFunction>(game::kFindIplSlot.address)(stem.c_str());
        if (slot < 0) {
            slot = reinterpret_cast<NameFunction>(game::kAddIplSlot.address)(stem.c_str());
        }
        return slot >= 0 ? game::kIplBase + slot : -1;
    }

    DataBindingCounts& counts_;
    const registry::Content& content_;
};

}  // namespace

DataBindingCounts BindStreamedData(const registry::Content& content,
                                   const std::vector<std::string>& listed) {
    DataBindingCounts counts;
    Binder binder(counts, content);
    std::set<std::string> done;
    for (const std::string& path : listed) {
        const FileEntry* file = content.files.Find(path);
        if (!file) {
            core::Log("vfs: %s lists %s, which no layer provides", kOrderFile, path.c_str());
            continue;
        }
        if (done.insert(PathKey(path)).second) {
            binder.Bind(*file);
        }
    }
    for (const char* directory : {"paths", "collision", "recordings", "scripts"}) {
        for (const FileEntry* file : content.files.LooseFilesUnder(directory)) {
            if (done.insert(PathKey(file->path)).second) {
                binder.Bind(*file);
            }
        }
    }
    return counts;
}

int32_t AddCollisionSlot(const char* name) {
    return g_addColSlot ? AddColSlotHook(name) : -1;
}

bool CreateColSlotHook() {
    return core::CreatePatternHook(game::kAddColSlot, reinterpret_cast<void*>(&AddColSlotHook),
                                   reinterpret_cast<void**>(&g_addColSlot));
}

}  // namespace vfs
