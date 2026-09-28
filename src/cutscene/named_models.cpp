#include "cutscene/named_models.h"

#include "cook/asset_stamps.h"
#include "cook/cook_store.h"
#include "core/log.h"
#include "core/module.h"
#include "cutscene/named_record.h"
#include "game/cutscene_addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "model/clump_record.h"
#include "model/gltf_document.h"
#include "texture/txd_builder.h"
#include "vfs/content_index.h"
#include "vfs/virtual_image.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <string>

namespace cutscene {
namespace {

using NameFunction = int32_t(__cdecl*)(const char*);

// The cooked file of a named asset's dictionary: its TXD, built without the
// uri images a ped or vehicle dictionary of the same asset would hold.
constexpr char kTxdSuffix[] = "named.txd";
// The cooked record of the model in the layout its slot takes
// (named_record.h).
constexpr char kPedSuffix[] = "named.ped";
constexpr char kClumpSuffix[] = "named.dff";

// CDirectory::DirectoryInfo.
struct DirectoryEntry {
    uint32_t offset;
    uint16_t size;
    uint16_t archiveSize;
    char name[game::kDirectoryNameSize];
};
static_assert(sizeof(DirectoryEntry) == 0x20);

struct NamedModel {
    const registry::Asset* asset;
    int32_t txdSlot;
    // The record is cooked in the ped loader's layout: a ped asset, which
    // the game loads into a ped slot.
    bool asPed;
};

std::vector<NamedModel> g_models;
// By lower-case path of the file bound (the cooked record or the glb) and
// by texture dictionary slot.
std::map<std::wstring, size_t> g_byFile;
std::map<int32_t, size_t> g_byTxd;
std::set<int32_t> g_loadedByName;
// Entries of the extra-objects directory once it outgrew the game's array.
std::vector<DirectoryEntry> g_entries;

// The cook store's ID of a model's record (cook_store.h): -2, -3, ...
int32_t CookId(size_t index) {
    return -2 - static_cast<int32_t>(index);
}

std::wstring FileKey(const std::wstring& path) {
    std::wstring key = path;
    std::transform(key.begin(), key.end(), key.begin(), [](wchar_t c) {
        return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c;
    });
    return key;
}

uint8_t* Directory() {
    return *reinterpret_cast<uint8_t**>(game::kExtraObjectsDirectory);
}

template <typename T>
T& Field(uint8_t* object, size_t offset) {
    return *reinterpret_cast<T*>(object + offset);
}

// Room for `more` entries: the game's array is replaced by one the plugin
// owns, with the entries copied, when it is too small.
void Reserve(uint8_t* directory, size_t more) {
    const uint32_t count = Field<uint32_t>(directory, game::kDirectoryCount);
    const uint32_t capacity = Field<uint32_t>(directory, game::kDirectoryCapacity);
    if (count + more <= capacity) {
        return;
    }
    const DirectoryEntry* entries = Field<DirectoryEntry*>(directory, game::kDirectoryEntries);
    std::vector<DirectoryEntry> grown(entries, entries + count);
    grown.resize(count + more);
    g_entries = std::move(grown);
    Field<DirectoryEntry*>(directory, game::kDirectoryEntries) = g_entries.data();
    Field<uint32_t>(directory, game::kDirectoryCapacity) = static_cast<uint32_t>(g_entries.size());
    Field<bool>(directory, game::kDirectoryOwnsEntries) = false;
    core::Log("cutscene: extra-objects directory grown from %u to %u entries",
              static_cast<unsigned>(capacity), static_cast<unsigned>(g_entries.size()));
}

// Replaces the entry of the name or appends one; true when it replaced one.
bool SetEntry(uint8_t* directory, const std::string& name, uint32_t offset, uint32_t sectors) {
    uint32_t& count = Field<uint32_t>(directory, game::kDirectoryCount);
    DirectoryEntry* entries = Field<DirectoryEntry*>(directory, game::kDirectoryEntries);
    for (uint32_t i = 0; i < count; ++i) {
        if (_stricmp(entries[i].name, name.c_str()) == 0) {
            entries[i].offset = offset;
            entries[i].size = static_cast<uint16_t>(sectors);
            return true;
        }
    }
    DirectoryEntry& entry = entries[count++];
    entry = {offset, static_cast<uint16_t>(sectors), 0, {}};
    std::memcpy(entry.name, name.c_str(), std::min(name.size(), game::kDirectoryNameSize - 1));
    return false;
}

int32_t DictionarySlot(const std::string& name) {
    const int32_t found =
        reinterpret_cast<NameFunction>(game::kFindTxdSlot.address)(name.c_str());
    return found >= 0 ? found
                      : reinterpret_cast<NameFunction>(game::kAddTxdSlot.address)(name.c_str());
}

bool IsNamedModel(const registry::Asset& asset) {
    return asset.loadedByName && !asset.glbPath.empty() &&
           (asset.type == registry::AssetType::kPed || asset.type == registry::AssetType::kClump);
}

// The named asset whose file the model's streaming resource reads, or
// nullptr.
const NamedModel* ModelOfResource(int32_t modelId) {
    if (modelId < 0 || modelId >= game::kStreamingInfoCount) {
        return nullptr;
    }
    const uint8_t* info = reinterpret_cast<const uint8_t*>(
        game::kStreamingInfo + static_cast<size_t>(modelId) * game::kStreamingInfoSize);
    if (info[game::kInfoImage] != vfs::VirtualImageSlot()) {
        return nullptr;
    }
    const vfs::StreamedFile* file =
        vfs::FileAt(*reinterpret_cast<const uint32_t*>(info + game::kInfoCdPosition));
    const auto found = file ? g_byFile.find(FileKey(file->physical)) : g_byFile.end();
    return found != g_byFile.end() ? &g_models[found->second] : nullptr;
}

// The streamed model IMG entries the directory still names.
size_t ArchiveEntries(uint8_t* directory) {
    const uint32_t count = Field<uint32_t>(directory, game::kDirectoryCount);
    const DirectoryEntry* entries = Field<DirectoryEntry*>(directory, game::kDirectoryEntries);
    size_t archived = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (entries[i].offset >> game::kDirectoryImageShift != vfs::VirtualImageSlot()) {
            core::Log("cutscene: %s stays in an IMG archive", entries[i].name);
            ++archived;
        }
    }
    return archived;
}

// The dictionary slot streams its cooked file when one is current, else the
// glb, whose loader then cooks it.
void BindDictionary(const registry::Content& content, const registry::Asset& asset,
                    int32_t txd) {
    const int32_t id = game::kTxdBase + txd;
    const std::string name = cook::AssetCookName(asset, kTxdSuffix);
    const uint64_t stamp = cook::AssetStamp(content, asset, kTxdSuffix, true);
    cook::CookedFile cooked;
    const bool bound = cook::Find(name, stamp, cooked)
                           ? vfs::BindFile(id, cooked.path, cooked.size) != 0
                           : vfs::BindFile(id, asset.glbPath, asset.glbSize) != 0;
    if (bound) {
        cook::SetTarget(id, name, stamp);
    }
}

// Adds the model's cooked record to the virtual image when it is current,
// else its glb, whose loader then cooks it; the record's target takes the
// model's cook ID. Returns the CD offset, or UINT32_MAX.
uint32_t AddModelFile(const registry::Content& content, const registry::Asset& asset,
                      bool asPed, int32_t cookId, uint32_t& sectors, std::wstring& path) {
    const char* suffix = asPed ? kPedSuffix : kClumpSuffix;
    const std::string name = cook::AssetCookName(asset, suffix);
    const uint64_t stamp = cook::AssetStamp(content, asset, suffix, false);
    cook::CookedFile cooked;
    if (!cook::Find(name, stamp, cooked)) {
        cooked = {asset.glbPath, asset.glbSize};
    }
    const uint32_t offset = vfs::AddFile(cooked.path, cooked.size, sectors);
    if (offset != UINT32_MAX) {
        cook::SetTarget(cookId, name, stamp);
        path = cooked.path;
    }
    return offset;
}

}  // namespace

size_t BindNamedModels(const registry::Content& content) {
    uint8_t* directory = Directory();
    if (!registry::NamedModelsServed() || !directory) {
        return 0;
    }
    std::vector<const registry::Asset*> assets;
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (IsNamedModel(asset)) {
            assets.push_back(&asset);
        }
    }
    Reserve(directory, assets.size());
    size_t replaced = 0;
    for (const registry::Asset* asset : assets) {
        const bool asPed = asset->type == registry::AssetType::kPed;
        uint32_t sectors = 0;
        std::wstring path;
        const uint32_t offset =
            AddModelFile(content, *asset, asPed, CookId(g_models.size()), sectors, path);
        const int32_t txd = offset != UINT32_MAX ? DictionarySlot(asset->modelName) : -1;
        if (txd < 0) {
            core::Log("cutscene: %s cannot be bound; the game loads it by name from the IMG "
                      "archives if they have it",
                      asset->path.c_str());
            continue;
        }
        const uint32_t tagged = static_cast<uint32_t>(vfs::VirtualImageSlot())
                                    << game::kDirectoryImageShift |
                                offset;
        replaced += SetEntry(directory, asset->modelName, tagged, sectors) ? 1 : 0;
        BindDictionary(content, *asset, txd);
        g_byFile[FileKey(path)] = g_models.size();
        g_byTxd[txd] = g_models.size();
        g_models.push_back({asset, txd, asPed});
    }
    const size_t archived = ArchiveEntries(directory);
    core::Log("cutscene: %u models loaded by name from the content (%u replace IMG entries); "
              "%u directory entries stay in IMG archives",
              static_cast<unsigned>(g_models.size()), static_cast<unsigned>(replaced),
              static_cast<unsigned>(archived));
    return g_models.size();
}

bool LoadNamedClump(game::RwStream* stream, int32_t modelId) {
    g_loadedByName.erase(modelId);
    const NamedModel* named = stream ? ModelOfResource(modelId) : nullptr;
    void* modelInfo = named ? game::ModelInfo(modelId) : nullptr;
    if (!modelInfo) {
        return false;
    }
    const registry::Asset& asset = *named->asset;
    const bool asPed = game::IsPedModel(modelInfo) && asset.type == registry::AssetType::kPed;
    model::ClumpRecord record;
    bool cooked = false;
    std::string error;
    game::RpClump* clump = BuildNamedModel(asset, asPed, stream, record, cooked, error);
    if (!clump) {
        core::Log("%s: model %d: %s; the model stays unloaded", asset.modelName.c_str(), modelId,
                  error.c_str());
        return false;
    }
    // A model loaded into a slot of the other layout keeps its record out of
    // the store.
    if (!cooked && asPed == named->asPed) {
        cook::SaveTarget(CookId(static_cast<size_t>(named - g_models.data())),
                         CookedNamedRecord(asPed, record));
    }
    game::SetModelClump(modelInfo, clump);
    g_loadedByName.insert(modelId);
    core::Log("%s: model %d loaded by name from %s", asset.modelName.c_str(), modelId,
              core::Narrow(asset.glbPath).c_str());
    return true;
}

std::vector<uint8_t> CookNamedModel(int32_t cookId) {
    const size_t index = static_cast<size_t>(-2 - static_cast<int64_t>(cookId));
    if (cookId > -2 || index >= g_models.size()) {
        return {};
    }
    const NamedModel& named = g_models[index];
    return CookNamedRecord(*named.asset, named.asPed);
}

std::vector<uint8_t> BuildNamedTxd(int32_t txdIndex) {
    const auto found = g_byTxd.find(txdIndex);
    if (found == g_byTxd.end()) {
        return {};
    }
    const registry::Asset& asset = *g_models[found->second].asset;
    model::GltfDocument document;
    std::string error;
    if (!document.Load(asset.glbPath, error)) {
        core::Log("%s: %s; its texture dictionary stays empty", asset.modelName.c_str(),
                  error.c_str());
        return {};
    }
    texture::DictionarySource source;
    source.glbDirectory = asset.directory;
    source.contentRoot = vfs::ContentRoot();
    source.providedElsewhere = [](const std::string&) { return false; };
    // A clump names vehicle.txd textures by uri; the game searches only the
    // model's dictionary and its parents for them and finds none.
    const cgltf_data& data = document.data();
    for (cgltf_size i = 0; asset.type == registry::AssetType::kClump && i < data.images_count;
         ++i) {
        if (data.images[i].uri) {
            source.excluded.push_back(&data.images[i]);
        }
    }
    core::Log("%s: texture dictionary %d built from the asset", asset.modelName.c_str(),
              txdIndex);
    return texture::BuildDictionary(document, source);
}

bool LoadedByName(int32_t modelId) {
    return g_loadedByName.count(modelId) != 0;
}

}  // namespace cutscene
