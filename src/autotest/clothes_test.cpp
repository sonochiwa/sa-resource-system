#include "autotest/clothes_test.h"

#include "autotest/dump_text.h"
#include "autotest/txd_dump.h"
#include "clothes/clothes_keys.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/clothes_addresses.h"
#include "game/game_api.h"
#include "game/rw_api.h"
#include "game/test_addresses.h"

#include <cstddef>
#include <cstring>
#include <initializer_list>

namespace autotest {
namespace {

using FindPlayerPedFunction = void*(__cdecl*)(int32_t);
using RebuildPlayerFunction = void(__cdecl*)(void*, bool);
using SetStatValueFunction = void(__cdecl*)(uint16_t, float);

constexpr uint32_t kFnvOffset = 2166136261u;
constexpr uint32_t kFnvPrime = 16777619u;
// The texture part of each model part (CClothes::GetDependentTexture).
constexpr size_t kModelPartOfTexture[game::kClothesTextureParts] = {
    0, 1, 3, 4, SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX,
    SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX, 5, 6, 7, 8, 9};

// A shop item: texture part, texture and model (none for tattoos).
struct Item {
    size_t part;
    const char* texture;
    const char* model;
};

struct Outfit {
    const char* label;
    std::initializer_list<Item> items;
    float fat;
    float muscle;
};

constexpr Item kDefault[] = {{0, "player_torso", "torso"}, {1, "player_face", "head"},
                             {2, "player_legs", "legs"}, {3, "foot", "feet"}};

// The native initial body has no clothing overlays; the builder supplies skin.
const Outfit kCutsceneOutfit = {"cutscene", {}, 0.0f, 50.0f};

const Outfit kOutfits[] = {
    {"default", {kDefault[0], kDefault[1], kDefault[2], kDefault[3]}, 0.0f, 0.0f},
    {"gang",
     {{0, "hoodyagreen", "hoodyA"}, {1, "hairgreen", "head"}, {2, "tracktrgang", "tracktr"},
      {3, "sneakerbincgang", "sneaker"}, {4, "4weed", nullptr}, {9, "9gun", nullptr},
      {12, "12bandit", nullptr}, {13, "neckgold", "neck2"}, {14, "watchpink", "watch"},
      {15, "glasses01dark", "glasses01"}, {16, "capgang", "cap"}},
     0.0f, 0.0f},
    {"suit",
     {{0, "suit1blk", "suit1"}, {1, "afro", "afro"}, {2, "suit1trblk", "suit1tr"},
      {3, "shoedressblk", "shoe"}, {15, "glasses04dark", "glasses04"},
      {16, "bowlerred", "bowler"}},
     0.0f, 0.0f},
    {"gimp", {kDefault[0], kDefault[1], kDefault[2], kDefault[3], {17, "gimpleg", "gimpleg"}},
     0.0f, 0.0f},
    {"balaclava",
     {kDefault[0], kDefault[1], {2, "denimsred", "jeans"}, kDefault[3],
      {17, "balaclava", "balaclava"}},
     0.0f, 0.0f},
    {"gang fat",
     {{0, "hoodyagreen", "hoodyA"}, {1, "hairgreen", "head"}, {2, "tracktrgang", "tracktr"},
      {3, "sneakerbincgang", "sneaker"}, {4, "4weed", nullptr}, {16, "capgang", "cap"}},
     1000.0f, 0.0f},
    {"gang muscle",
     {{0, "hoodyagreen", "hoodyA"}, {1, "hairgreen", "head"}, {2, "tracktrgang", "tracktr"},
      {3, "sneakerbincgang", "sneaker"}, {4, "4weed", nullptr}, {16, "capgang", "cap"}},
     0.0f, 1000.0f},
    {"suit fat and muscle",
     {{0, "suit1blk", "suit1"}, {1, "afro", "afro"}, {2, "suit1trblk", "suit1tr"},
      {3, "shoedressblk", "shoe"}},
     800.0f, 700.0f},
    {"default half fat", {kDefault[0], kDefault[1], kDefault[2], kDefault[3]}, 600.0f, 250.0f},
};

constexpr const core::PatternSite* kSites[] = {&game::kFindPlayerPed, &game::kRebuildPlayer,
                                               &game::kSetStatValue};

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

class Hash {
public:
    void Add(const void* data, size_t size) {
        const auto* bytes = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < size; ++i) {
            value = (value ^ bytes[i]) * kFnvPrime;
        }
    }
    uint32_t value = kFnvOffset;
};

void Dress(void* desc, const Outfit& outfit) {
    auto* models = &Field<uint32_t>(desc, game::kClothesModelKeys);
    auto* textures = &Field<uint32_t>(desc, game::kClothesTextureKeys);
    std::memset(models, 0, game::kClothesModelParts * sizeof(uint32_t));
    std::memset(textures, 0, game::kClothesTextureParts * sizeof(uint32_t));
    for (const Item& item : outfit.items) {
        textures[item.part] = clothes::UppercaseKey(item.texture);
        const size_t model = kModelPartOfTexture[item.part];
        if (model != SIZE_MAX && item.model) {
            models[model] = clothes::UppercaseKey(item.model);
        }
    }
}

const game::RpAtomic* FirstAtomic(const game::RpClump* clump) {
    const game::RwLLLink* first = clump->atomicList.link.next;
    if (first == &clump->atomicList.link) {
        return nullptr;
    }
    return reinterpret_cast<const game::RpAtomic*>(reinterpret_cast<const uint8_t*>(first) -
                                                   offsetof(game::RpAtomic, inClumpLink));
}

Lines GeometryLines(const game::RpGeometry& geometry) {
    const size_t count = static_cast<size_t>(geometry.numVertices);
    const game::RpMorphTarget& target = geometry.morphTarget[0];
    Hash positions;
    Hash normals;
    Hash uvs;
    Hash triangles;
    Hash skin;
    positions.Add(target.verts, count * sizeof(game::RwV3d));
    if (target.normals) {
        normals.Add(target.normals, count * sizeof(game::RwV3d));
    }
    if (geometry.numTexCoordSets > 0) {
        uvs.Add(geometry.texCoords[0], count * sizeof(game::RwTexCoords));
    }
    triangles.Add(geometry.triangles,
                  static_cast<size_t>(geometry.numTriangles) * sizeof(game::RpTriangle));
    if (const game::RpSkin* rpSkin = game::RpSkinGeometryGetSkin(&geometry)) {
        skin.Add(rpSkin->vertexBoneIndices, count * sizeof(uint32_t));
        skin.Add(rpSkin->vertexBoneWeights, count * sizeof(game::RwMatrixWeights));
    }
    Lines lines = {Format("geometry flags=0x%X vertices=%d triangles=%d materials=%d",
                          geometry.flags, geometry.numVertices, geometry.numTriangles,
                          geometry.matList.numMaterials),
                   Format("hash positions=%08X normals=%08X uv=%08X triangles=%08X skin=%08X",
                          positions.value, normals.value, uvs.value, triangles.value,
                          skin.value)};
    for (int32_t m = 0; m < geometry.matList.numMaterials; ++m) {
        const game::RpMaterial* material = geometry.matList.materials[m];
        const game::RwRGBA& c = material->color;
        lines.push_back(Format("material %d colour=%02X%02X%02X%02X texture=%s", m, c.red,
                               c.green, c.blue, c.alpha,
                               material->texture ? material->texture->name : "-"));
    }
    return lines;
}

void DumpPlayer(const Outfit& outfit, void* player) {
    core::Log("--- clothes dump begin: %s ---", outfit.label);
    core::Log("stats fat=%s muscle=%s", Number(outfit.fat).c_str(), Number(outfit.muscle).c_str());
    const auto* clump = Field<game::RpClump*>(player, game::kEntityRwObject);
    const game::RpAtomic* atomic = clump ? FirstAtomic(clump) : nullptr;
    if (!atomic || !atomic->geometry) {
        core::Log("the player has no clump");
    } else {
        Emit(GeometryLines(*atomic->geometry));
    }
    void* modelInfo = game::ModelInfo(0);
    Emit(DictionaryBlock("txd", modelInfo ? game::ModelTxdIndex(modelInfo) : -1));
    core::Log("--- clothes dump end ---");
}

}  // namespace

bool RunClothesTest() {
    for (const core::PatternSite* site : kSites) {
        if (!core::VerifyPattern(*site)) {
            core::Log("autotest: clothes test not run");
            return false;
        }
    }
    const auto findPlayer = reinterpret_cast<FindPlayerPedFunction>(game::kFindPlayerPed.address);
    const auto rebuild = reinterpret_cast<RebuildPlayerFunction>(game::kRebuildPlayer.address);
    const auto setStat = reinterpret_cast<SetStatValueFunction>(game::kSetStatValue.address);
    void* player = findPlayer(-1);
    void* data = player ? Field<void*>(player, game::kPedPlayerData) : nullptr;
    void* desc = data ? Field<void*>(data, game::kPlayerDataClothes) : nullptr;
    if (!desc) {
        core::Log("autotest: no player to dress");
        return false;
    }
    for (const Outfit& outfit : kOutfits) {
        Dress(desc, outfit);
        setStat(game::kStatFat, outfit.fat);
        setStat(game::kStatMuscle, outfit.muscle);
        rebuild(player, false);
        DumpPlayer(outfit, player);
    }
    return true;
}

bool PrepareCutscenePlayer() {
    for (const core::PatternSite* site : kSites) {
        if (!core::VerifyPattern(*site)) {
            core::Log("autotest: cutscene clothing setup not run");
            return false;
        }
    }
    const auto findPlayer = reinterpret_cast<FindPlayerPedFunction>(game::kFindPlayerPed.address);
    void* player = findPlayer(-1);
    void* data = player ? Field<void*>(player, game::kPedPlayerData) : nullptr;
    void* desc = data ? Field<void*>(data, game::kPlayerDataClothes) : nullptr;
    if (!desc) {
        core::Log("autotest: no player for cutscene clothing setup");
        return false;
    }
    Dress(desc, kCutsceneOutfit);
    const auto setStat = reinterpret_cast<SetStatValueFunction>(game::kSetStatValue.address);
    setStat(game::kStatFat, kCutsceneOutfit.fat);
    setStat(game::kStatMuscle, kCutsceneOutfit.muscle);
    reinterpret_cast<RebuildPlayerFunction>(game::kRebuildPlayer.address)(player, false);
    core::Log("autotest: cutscene player uses initial body parts, fat %.1f muscle %.1f",
              kCutsceneOutfit.fat, kCutsceneOutfit.muscle);
    return true;
}

}  // namespace autotest
