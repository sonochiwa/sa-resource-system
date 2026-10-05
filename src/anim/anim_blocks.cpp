#include "anim/anim_blocks.h"

#include "core/log.h"
#include "game/anim_addresses.h"
#include "game/loader_addresses.h"
#include "native/asset_stamps.h"
#include "native/native_store.h"
#include "vfs/virtual_image.h"

#include <cstring>
#include <map>

namespace anim {
namespace {

using RegisterAnimBlockFunction = int32_t(__cdecl*)(const char*);

// The native file of a streamed block: its ANP3 package.
constexpr char kNativeSuffix[] = "anp3";

std::map<int32_t, BoundBlock> g_bound;

const char* BlockName(int32_t index) {
    return reinterpret_cast<const char*>(game::kAnimBlocks + index * game::kAnimBlockSize);
}

int32_t BlockCount() {
    return *reinterpret_cast<const int32_t*>(game::kNumAnimBlocks);
}

// The block of a library: the one of its name, or a new block, registered
// the way LoadCdDirectory registers an IFP of a new name.
int32_t BlockFor(const registry::Asset& asset) {
    int32_t index = FindBlockIndex(asset.modelName.c_str());
    if (index >= 0) {
        return index;
    }
    if (BlockCount() >= game::kAnimBlockCount) {
        core::Log("anim: %s: all %d animation blocks are in use; not loaded", asset.path.c_str(),
                  game::kAnimBlockCount);
        return -1;
    }
    index = reinterpret_cast<RegisterAnimBlockFunction>(game::kRegisterAnimBlock.address)(
        asset.modelName.c_str());
    core::Log("anim: %s: new animation block %d", asset.path.c_str(), index);
    return index;
}

}  // namespace

int32_t FindBlockIndex(const char* name) {
    for (int32_t i = 0; i < BlockCount(); ++i) {
        if (_strnicmp(BlockName(i), name, game::kAnimBlockNameSize) == 0) {
            return i;
        }
    }
    return -1;
}

size_t BindAnimationBlocks(const registry::Content& content) {
    if (!registry::IsServed(registry::AssetType::kAnimationLibrary)) {
        return 0;
    }
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (asset.type != registry::AssetType::kAnimationLibrary || asset.preload ||
            asset.cutscene || asset.glbPath.empty()) {
            continue;
        }
        const int32_t index = BlockFor(asset);
        if (index < 0) {
            continue;
        }
        const int32_t id = game::kIfpBase + index;
        BoundBlock block;
        block.index = index;
        block.name = asset.modelName;
        std::vector<native::Target> targets =
            native::AssetTargets(content, asset, kNativeSuffix, false);
        while (block.copy + 1 < targets.size() && native::Failed(targets[block.copy])) {
            ++block.copy;
        }
        const bool lower = block.copy > 0;
        block.glbPath = lower ? asset.lower[block.copy - 1].glbPath : asset.glbPath;
        const uint64_t glbSize = lower ? asset.lower[block.copy - 1].glbSize : asset.glbSize;
        targets.erase(targets.begin(), targets.begin() + static_cast<std::ptrdiff_t>(block.copy));
        native::StoredFile stored;
        const bool bound = native::Find(targets.front().name, targets.front().stamp, stored)
                               ? vfs::BindFile(id, stored.path, stored.size) != 0
                               : vfs::BindFile(id, block.glbPath, glbSize) != 0;
        if (!bound) {
            core::Log("anim: %s: cannot bind block %d", asset.path.c_str(), index);
            continue;
        }
        native::SetTargets(id, std::move(targets));
        g_bound[index] = std::move(block);
    }
    return g_bound.size();
}

const BoundBlock* FindBoundBlock(int32_t index) {
    const auto found = g_bound.find(index);
    return found != g_bound.end() ? &found->second : nullptr;
}

const registry::Asset* FindServedLibrary(const char* name) {
    const registry::Content* content = registry::ActiveContent();
    if (!content || !registry::IsServed(registry::AssetType::kAnimationLibrary)) {
        return nullptr;
    }
    const registry::Asset* asset = content->assets.FindByModelName(name);
    return asset && asset->type == registry::AssetType::kAnimationLibrary ? asset : nullptr;
}

}  // namespace anim
