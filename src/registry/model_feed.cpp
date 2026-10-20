#include "registry/model_feed.h"

#include "core/code_patch.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "registry/content_scan.h"
#include "registry/ide_lines.h"
#include "vehicle/vehicle_classes.h"

#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace registry {
namespace {

using LineLoader = int32_t(__cdecl*)(const char*);
using MatchAllModelStringsFunction = void(__cdecl*)();

struct LoaderHook {
    AssetType type;
    const core::PatternSite& site;
    LineLoader original;
};

LoaderHook g_loaders[] = {
    {AssetType::kObject, game::kLoadObject, nullptr},
    {AssetType::kTimedObject, game::kLoadTimeObject, nullptr},
    {AssetType::kAnimatedObject, game::kLoadAnimatedClumpObject, nullptr},
    {AssetType::kVehicle, game::kLoadVehicleObject, nullptr},
    {AssetType::kPed, game::kLoadPedObject, nullptr},
    {AssetType::kWeapon, game::kLoadWeaponObject, nullptr},
    {AssetType::kClump, game::kLoadClumpObject, nullptr},
};

MatchAllModelStringsFunction g_matchAllModelStrings = nullptr;
std::function<bool(int32_t)> g_claim;
std::function<void(const Content&)> g_prepared;
std::set<int32_t> g_fed;
size_t g_replaced = 0;

void CorrectFakeHeliType() {
    const core::CodeSite& corrected = game::kCorrectFakeHeliType;
    if (core::IsReadable(corrected.address, corrected.size) &&
        std::memcmp(reinterpret_cast<const void*>(corrected.address), corrected.bytes,
                    corrected.size) == 0) {
        core::Log("registry: f_heli already uses the rcHeli type");
        return;
    }
    const int32_t type = static_cast<int32_t>(vehicle::VehicleClass::kRcHeli);
    if (core::PatchCode(game::kFakeHeliType, game::kFakeHeliTypeOperand, &type, sizeof(type))) {
        core::Log("registry: f_heli uses the rcHeli type");
    } else {
        core::Log("registry: f_heli correction unavailable; rcHeli models may not load");
    }
}

LineLoader LoaderFor(AssetType type) {
    // Upgrade parts are objs models.
    type = type == AssetType::kUpgrade ? AssetType::kObject : type;
    for (const LoaderHook& loader : g_loaders) {
        if (loader.type == type) {
            return loader.original;
        }
    }
    return nullptr;
}

std::string LineFor(const Asset& asset, int32_t id, const std::string& vanillaTxd) {
    const std::string& txd = !asset.textureDictionary.empty() ? asset.textureDictionary
                             : !vanillaTxd.empty()            ? vanillaTxd
                                                              : asset.modelName;
    return ComposeIdeLine(id, asset.modelName, txd, asset.ideTail);
}

// A vanilla IDE line of a served model is replaced by the asset's line, fed
// to the loader of the asset's type; the vanilla texture dictionary name is
// kept unless the asset names one.
int32_t Replace(size_t index, const char* line) {
    int id = -1;
    char name[64] = {};
    char txd[64] = {};
    const Asset* asset = nullptr;
    if (ActiveContent() && std::sscanf(line, "%d %63s %63s", &id, name, txd) >= 1) {
        asset = ServedAsset(id);
    }
    if (!asset) {
        return g_loaders[index].original(line);
    }
    if (!g_fed.insert(id).second) {
        return id;
    }
    ++g_replaced;
    return LoaderFor(asset->type)(LineFor(*asset, id, txd).c_str());
}

template <size_t Index>
int32_t __cdecl LoadLineHook(const char* line) {
    return Replace(Index, line);
}

constexpr LineLoader kHooks[] = {&LoadLineHook<0>, &LoadLineHook<1>, &LoadLineHook<2>,
                                 &LoadLineHook<3>, &LoadLineHook<4>, &LoadLineHook<5>,
                                 &LoadLineHook<6>};
static_assert(std::size(kHooks) == std::size(g_loaders));

void FeedRemaining(const Content& content) {
    std::map<std::string, std::pair<size_t, size_t>> counts;
    for (const Asset& asset : content.assets.Assets()) {
        if (!IsServed(asset.type) || asset.loadedByName || !LoaderFor(asset.type)) {
            continue;
        }
        for (int32_t id : asset.ids) {
            if (g_fed.count(id) != 0) {
                ++counts[TypeName(asset.type)].first;
                continue;
            }
            if (game::ModelInfo(id)) {
                core::Log("registry: %s: ID %d is already defined by an IDE line; skipped",
                          asset.path.c_str(), id);
                continue;
            }
            if (asset.newId && !g_claim(id)) {
                core::Log("registry: %s: no model info can be created for new ID %d; skipped",
                          asset.path.c_str(), id);
                continue;
            }
            const std::string line = LineFor(asset, id, std::string());
            core::Log("registry: %s: %s", asset.path.c_str(), line.c_str());
            LoaderFor(asset.type)(line.c_str());
            g_fed.insert(id);
            ++counts[TypeName(asset.type)].second;
        }
    }
    for (const auto& [type, count] : counts) {
        core::Log("registry: %s models from the glbs: %u replaced IDE lines, %u added",
                  type.c_str(), static_cast<unsigned>(count.first),
                  static_cast<unsigned>(count.second));
    }
}

void __cdecl MatchAllModelStringsHook() {
    if (const Content* content = ActiveContent()) {
        FeedRemaining(*content);
        g_prepared(*content);
    }
    g_matchAllModelStrings();
}

}  // namespace

bool CreateModelFeedHooks(std::function<bool(int32_t)> claim,
                          std::function<void(const Content&)> prepared) {
    g_claim = std::move(claim);
    g_prepared = std::move(prepared);
    size_t created = 0;
    for (; created < std::size(g_loaders); ++created) {
        LoaderHook& loader = g_loaders[created];
        if (!core::CreatePatternHook(loader.site, reinterpret_cast<void*>(kHooks[created]),
                                     reinterpret_cast<void**>(&loader.original))) {
            break;
        }
    }
    const bool all = created == std::size(g_loaders) &&
                     core::CreatePatternHook(game::kMatchAllModelStrings,
                                             reinterpret_cast<void*>(&MatchAllModelStringsHook),
                                             reinterpret_cast<void**>(&g_matchAllModelStrings));
    if (!all) {
        for (size_t i = 0; i < created; ++i) {
            core::RemovePatternHook(g_loaders[i].site);
        }
        core::Log("registry: IDE line hooks not installed");
    } else {
        CorrectFakeHeliType();
    }
    return all;
}

size_t ReplacedLineCount() {
    return g_replaced;
}

}  // namespace registry
