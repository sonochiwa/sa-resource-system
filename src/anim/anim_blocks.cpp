#include "anim/anim_blocks.h"

#include "cook/asset_stamps.h"
#include "cook/cook_store.h"
#include "core/log.h"
#include "core/module.h"
#include "game/anim_addresses.h"
#include "game/loader_addresses.h"
#include "vfs/virtual_image.h"

#include <windows.h>

#include <cstring>
#include <map>

namespace anim {
namespace {

using RegisterAnimBlockFunction = int32_t(__cdecl*)(const char*);

// The cooked file of a streamed block: its ANP3 package.
constexpr char kCookSuffix[] = "anp3";

std::map<int32_t, BoundBlock> g_bound;

uint8_t* StreamingInfo(int32_t id) {
    return reinterpret_cast<uint8_t*>(game::kStreamingInfo + id * game::kStreamingInfoSize);
}

template <typename T>
T Read(const uint8_t* base, size_t offset) {
    return *reinterpret_cast<const T*>(base + offset);
}

const char* BlockName(int32_t index) {
    return reinterpret_cast<const char*>(game::kAnimBlocks + index * game::kAnimBlockSize);
}

int32_t BlockCount() {
    return *reinterpret_cast<const int32_t*>(game::kNumAnimBlocks);
}

// The block of a library, registered the way LoadCdDirectory registers an
// IFP when the IMG archives had none of that name.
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
        const uint8_t* info = StreamingInfo(id);
        BoundBlock block;
        block.index = index;
        block.name = asset.modelName;
        std::vector<cook::Target> targets =
            cook::AssetTargets(content, asset, kCookSuffix, false);
        while (block.copy + 1 < targets.size() && cook::Failed(targets[block.copy])) {
            ++block.copy;
        }
        const bool lower = block.copy > 0;
        block.glbPath = lower ? asset.lower[block.copy - 1].glbPath : asset.glbPath;
        const uint64_t glbSize = lower ? asset.lower[block.copy - 1].glbSize : asset.glbSize;
        block.image = Read<uint8_t>(info, game::kInfoImage);
        block.offset = Read<uint32_t>(info, game::kInfoCdPosition);
        block.sectors = Read<uint32_t>(info, game::kInfoCdSize);
        targets.erase(targets.begin(), targets.begin() + static_cast<std::ptrdiff_t>(block.copy));
        cook::CookedFile cooked;
        const bool bound = cook::Find(targets.front().name, targets.front().stamp, cooked)
                               ? vfs::BindFile(id, cooked.path, cooked.size) != 0
                               : vfs::BindFile(id, block.glbPath, glbSize) != 0;
        if (!bound) {
            core::Log("anim: %s: cannot bind block %d", asset.path.c_str(), index);
            continue;
        }
        cook::SetTargets(id, std::move(targets));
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

bool ReadArchivedIfp(const BoundBlock& block, std::vector<uint8_t>& bytes) {
    if (block.sectors == 0) {
        return false;
    }
    const char* image = reinterpret_cast<const char*>(
        game::kStreamingFiles + block.image * game::kStreamingFileSize);
    const std::wstring path = core::GameDirectory() + L"\\" +
                              std::wstring(image, image + std::strlen(image));
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        core::Log("anim: cannot open %s (error %lu)", image, GetLastError());
        return false;
    }
    LARGE_INTEGER position;
    position.QuadPart = static_cast<LONGLONG>(block.offset) * game::kSectorSize;
    bytes.resize(static_cast<size_t>(block.sectors) * game::kSectorSize);
    DWORD read = 0;
    const bool ok = SetFilePointerEx(file, position, nullptr, FILE_BEGIN) &&
                    ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read,
                             nullptr) &&
                    read == bytes.size();
    if (!ok) {
        core::Log("anim: cannot read block %s from %s (error %lu)", block.name.c_str(), image,
                  GetLastError());
    }
    CloseHandle(file);
    return ok;
}

}  // namespace anim
