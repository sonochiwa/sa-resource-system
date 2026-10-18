#include "clothes/clothes_loader.h"

#include "clothes/clothes_clump.h"
#include "clothes/clothes_index.h"
#include "clothes/clothes_keys.h"
#include "clothes/clothes_plan.h"
#include "clothes/clothes_texture.h"
#include "core/call_redirect.h"
#include "core/file.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/clothes_addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "model/gltf_document.h"
#include "registry/content_scan.h"
#include "vfs/virtual_image.h"

#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>

namespace clothes {
namespace {

using FindItemFunction = bool(__thiscall*)(void*, uint32_t, uint32_t*, uint32_t*);
using RequestFileFunction = void(__cdecl*)(int32_t, int32_t, uint32_t, int32_t, int32_t);
using ReadDirFileFunction = void(__thiscall*)(void*, const char*);
using AddImageFunction = int32_t(__cdecl*)(const char*, bool);

// Marks a position FindItem hands out for content: player.img positions are
// sector numbers far below it.
constexpr uint32_t kContentPosition = 0x40000000;

// A file offered to the builder, from FindItem until its request loads.
struct Offer {
    std::string name;
    std::string path;
    uint32_t fileKey = 0;
    std::shared_ptr<const ClothesPlan> plan;
    std::vector<uint8_t> txd;
};

FindItemFunction g_findItem = nullptr;
RequestFileFunction g_requestFile = nullptr;
// The directory reads of CClothesBuilder::LoadCdDirectory and
// CreateSkinnedClump.
ReadDirFileFunction g_readDirFile[2] = {};
AddImageFunction g_addImage = nullptr;
std::unique_ptr<ClothesIndex> g_index;
bool g_indexTried = false;
// Keys whose content failed a check; they are reported once.
std::set<uint32_t> g_failed;
// Virtual image offsets of the files already added, by physical path.
std::map<std::wstring, uint32_t> g_offsets;
std::map<uint32_t, Offer> g_offers;
std::map<int32_t, Offer> g_requests;

void* PlayerImgDirectory() {
    return reinterpret_cast<void*>(game::kPlayerImgDirectory);
}

const ClothesIndex* Index() {
    const registry::Content* content = registry::ActiveContent();
    if (g_indexTried || !content) {
        return g_index.get();
    }
    g_indexTried = true;
    if (!GameKeyTableMatches()) {
        core::Log("clothes: the game's CKeyGen table is not CRC-32; clothes load from player.img");
        return nullptr;
    }
    g_index = std::make_unique<ClothesIndex>();
    g_index->Build(*content);
    core::Log("clothes: %u items and %u textures in the content",
              static_cast<unsigned>(g_index->ModelCount()),
              static_cast<unsigned>(g_index->TextureCount()));
    return g_index.get();
}

// Logs once per key that the builder asked for an item the content cannot
// give it; the item is then missing from the player.
void ReportMissing(uint32_t key, const std::string& what) {
    if (g_failed.insert(key).second) {
        core::Log("clothes: ERROR: %s; the item is not built", what.c_str());
    }
}

bool Prepare(const ClothesEntry& entry, bool model, Offer& offer, std::string& error) {
    const ClothesFile& file = entry.file;
    offer.name = file.name;
    offer.path = file.path;
    if (model) {
        model::GltfDocument document;
        auto plan = std::make_shared<ClothesPlan>();
        std::vector<std::string> warnings;
        if (!document.Load(file.physical, error) ||
            !PlanClothes(document, *plan, warnings, error)) {
            return false;
        }
        DescribeMaterials(document, *plan);
        for (const std::string& warning : warnings) {
            core::Log("clothes: %s: %s", file.path.c_str(), warning.c_str());
        }
        model::LogRigid("clothes: " + file.path, plan->skeleton.rigid);
        offer.plan = std::move(plan);
        return true;
    }
    std::vector<TextureFile> textures;
    for (const ClothesFile& texture : entry.textures) {
        textures.push_back({texture.name, {}});
        if (!core::ReadWholeFile(texture.physical, textures.back().png)) {
            error = texture.path + " cannot be read";
            return false;
        }
    }
    offer.txd = BuildTextureTxd(textures, error);
    if (offer.txd.empty() && error.empty()) {
        error = "an image cannot be decoded";
    }
    return !offer.txd.empty();
}

// A position and size in the virtual image for the file, or false when the
// streaming buffer cannot hold it.
bool Place(const ClothesFile& file, uint32_t& offset, uint32_t& sectors, std::string& error) {
    const uint32_t buffer = *reinterpret_cast<const uint32_t*>(game::kStreamingBufferSize);
    const auto known = g_offsets.find(file.physical);
    if (known != g_offsets.end()) {
        offset = known->second;
        sectors = static_cast<uint32_t>((file.size + game::kSectorSize - 1) / game::kSectorSize);
    } else {
        offset = vfs::AddFile(file.physical, file.size, sectors);
        if (offset == UINT32_MAX) {
            error = "the virtual image is not available";
            return false;
        }
        g_offsets.emplace(file.physical, offset);
    }
    // A file larger than a channel's half loads alone into the whole buffer.
    if (sectors > 2 * buffer) {
        error = "the file is larger than the streaming buffer";
        return false;
    }
    return true;
}

bool Offered(uint32_t key, uint32_t* offset, uint32_t* size) {
    const ClothesIndex* index = Index();
    if (!index || g_failed.count(key) != 0) {
        return false;
    }
    const ClothesEntry* model = index->FindModel(key);
    const ClothesEntry* entry = model ? model : index->FindTexture(key);
    if (!entry) {
        char text[64] = {};
        std::snprintf(text, sizeof(text), "no layer has the item of key 0x%08X", key);
        ReportMissing(key, text);
        return false;
    }
    const ClothesFile* file = &entry->file;
    Offer offer;
    offer.fileKey = key;
    uint32_t placed = 0;
    uint32_t sectors = 0;
    std::string error;
    if (!Prepare(*entry, model != nullptr, offer, error) || !Place(*file, placed, sectors, error)) {
        ReportMissing(key, file->path + ": " + error);
        return false;
    }
    g_offers[placed] = std::move(offer);
    *offset = kContentPosition | placed;
    *size = sectors;
    return true;
}

bool __fastcall FindItemHook(void* directory, void*, uint32_t key, uint32_t* offset,
                             uint32_t* size) {
    if (directory == PlayerImgDirectory() && Offered(key, offset, size)) {
        return true;
    }
    return g_findItem(directory, key, offset, size);
}

void __cdecl RequestFileHook(int32_t id, int32_t position, uint32_t size, int32_t image,
                             int32_t flags) {
    const auto content = static_cast<uint32_t>(position);
    const int32_t clothesImage = *reinterpret_cast<const int32_t*>(game::kClothesImageId);
    g_requests.erase(id);
    if (image == clothesImage && (content & kContentPosition) != 0) {
        const uint32_t placed = content & ~kContentPosition;
        const auto found = g_offers.find(placed);
        if (found != g_offers.end()) {
            g_requests[id] = std::move(found->second);
            g_offers.erase(found);
        }
        position = static_cast<int32_t>(placed);
        image = vfs::VirtualImageSlot();
    }
    g_requestFile(id, position, size, image, flags);
}

// With content the builder's player.img directory stays empty: FindItem
// answers every item from the content. Without content the game reads it.
template <size_t Site>
void __fastcall ReadPlayerImgDirectoryHook(void* directory, void*, const char* path) {
    if (!Index()) {
        g_readDirFile[Site](directory, path);
    }
}

// With content CClothes::ms_clothesImageId is the virtual image, where
// RequestFile sends the items; player.img is never opened.
int32_t __cdecl AddPlayerImageHook(const char* path, bool notPlayerImg) {
    if (Index() && vfs::ReserveVirtualImage()) {
        return vfs::VirtualImageSlot();
    }
    return g_addImage(path, notPlayerImg);
}

}  // namespace

bool CreateClothesHooks() {
    if (!core::CallSiteUsable(game::kReadPlayerImgDirectory) ||
        !core::CallSiteUsable(game::kReadPlayerImgDirectoryInBuild) ||
        !core::CallSiteUsable(game::kAddPlayerImage) ||
        !core::CreatePatternHook(game::kDirectoryFindItem, reinterpret_cast<void*>(&FindItemHook),
                                 reinterpret_cast<void**>(&g_findItem))) {
        core::Log("clothes: hooks not installed; clothes load from player.img");
        return false;
    }
    if (!core::CreatePatternHook(game::kRequestFile, reinterpret_cast<void*>(&RequestFileHook),
                                 reinterpret_cast<void**>(&g_requestFile))) {
        core::RemovePatternHook(game::kDirectoryFindItem);
        core::Log("clothes: hooks not installed; clothes load from player.img");
        return false;
    }
    // The calls run at state 8 and later, long after this; they are live at once.
    core::RedirectCall(game::kReadPlayerImgDirectory,
                       reinterpret_cast<void*>(&ReadPlayerImgDirectoryHook<0>),
                       reinterpret_cast<void**>(&g_readDirFile[0]));
    core::RedirectCall(game::kReadPlayerImgDirectoryInBuild,
                       reinterpret_cast<void*>(&ReadPlayerImgDirectoryHook<1>),
                       reinterpret_cast<void**>(&g_readDirFile[1]));
    core::RedirectCall(game::kAddPlayerImage, reinterpret_cast<void*>(&AddPlayerImageHook),
                       reinterpret_cast<void**>(&g_addImage));
    return true;
}

bool LoadClump(game::RwStream* stream, int32_t modelId) {
    const auto found = g_requests.find(modelId);
    if (found == g_requests.end() || !stream) {
        return false;
    }
    const Offer offer = std::move(found->second);
    g_requests.erase(found);
    void* modelInfo = game::ModelInfo(modelId);
    std::string error = "model " + std::to_string(modelId) + " has no model info";
    game::RpClump* clump =
        modelInfo && offer.plan ? BuildClothesClump(*offer.plan, error) : nullptr;
    if (!clump) {
        ReportMissing(offer.fileKey, offer.path + ": " + error);
        return false;
    }
    game::SetModelClump(modelInfo, clump);
    core::Log("clothes: %s: model %d built from the asset", offer.path.c_str(), modelId);
    return true;
}

std::vector<uint8_t> BuildTxd(int32_t txdIndex) {
    const auto found = g_requests.find(game::kTxdBase + txdIndex);
    if (found == g_requests.end()) {
        return {};
    }
    const Offer offer = std::move(found->second);
    g_requests.erase(found);
    core::Log("clothes: %s: texture dictionary %d built from the PNG files", offer.path.c_str(),
              txdIndex);
    return offer.txd;
}

}  // namespace clothes
