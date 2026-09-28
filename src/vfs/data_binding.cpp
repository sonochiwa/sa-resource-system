#include "vfs/data_binding.h"

#include "collision/collision_cache.h"
#include "core/file.h"
#include "core/json.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/loader_addresses.h"
#include "vfs/logical_path.h"
#include "vfs/virtual_image.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace vfs {
namespace {

constexpr char kOrderFile[] = "maps/streaming.json";
constexpr int32_t kPathNodeFiles = 64;
constexpr size_t kImageNameLength = 40;

using NameFunction = int32_t(__cdecl*)(const char*);
using RegisterScriptFunction = int32_t(__thiscall*)(void*, const char*);

NameFunction g_addColSlot = nullptr;
std::map<std::string, int32_t> g_colSlots;

int32_t __cdecl AddColSlotHook(const char* name) {
    const int32_t slot = g_addColSlot(name);
    g_colSlots[PathKey(name)] = slot;
    return slot;
}

bool ArchiveLoaded(const char* fileName) {
    for (size_t i = 0; i < game::kStreamingFileCount; ++i) {
        const char* name =
            reinterpret_cast<const char*>(game::kStreamingFiles + i * game::kStreamingFileSize);
        const size_t length = strnlen(name, kImageNameLength);
        const size_t wanted = std::strlen(fileName);
        if (length >= wanted && _strnicmp(name + length - wanted, fileName, wanted) == 0) {
            return true;
        }
    }
    return false;
}

std::vector<std::string> ListedFiles(const FileIndex& index) {
    std::vector<std::string> paths;
    const FileEntry* order = index.Find(kOrderFile);
    std::vector<uint8_t> bytes;
    core::JsonValue root;
    std::string error;
    if (!order || !core::ReadWholeFile(order->physical, bytes) ||
        !core::ParseJson(reinterpret_cast<const char*>(bytes.data()), bytes.size(), root,
                         error)) {
        core::Log("vfs: %s is missing or unreadable; streamed data keeps vanilla order only "
                  "where the IMG archives register it",
                  kOrderFile);
        return paths;
    }
    if (const core::JsonValue* list = root.Find("resources")) {
        for (const core::JsonValue& item : list->Items()) {
            paths.push_back(item.AsString(""));
        }
    }
    return paths;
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
        : counts_(counts),
          content_(content),
          registerRecordings_(!ArchiveLoaded("CARREC.IMG")),
          registerScripts_(!ArchiveLoaded("SCRIPT.IMG")) {}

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
        } else if (extension == "rrr" && registerRecordings_) {
            id = game::kRrrBase +
                 reinterpret_cast<NameFunction>(game::kRegisterRecordingFile.address)(stem.c_str());
            counter = &counts_.recordings;
        } else if (extension == "scm" && registerScripts_) {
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
    bool registerRecordings_;
    bool registerScripts_;
};

}  // namespace

DataBindingCounts BindStreamedData(const registry::Content& content) {
    DataBindingCounts counts;
    Binder binder(counts, content);
    std::set<std::string> done;
    for (const std::string& path : ListedFiles(content.files)) {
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

bool CreateColSlotHook() {
    return core::CreatePatternHook(game::kAddColSlot, reinterpret_cast<void*>(&AddColSlotHook),
                                   reinterpret_cast<void**>(&g_addColSlot));
}

}  // namespace vfs
