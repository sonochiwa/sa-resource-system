#include "autotest/txd_dump.h"

#include "game/addresses.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "game/rw_api.h"

#include <algorithm>
#include <cstddef>
#include <string>

namespace autotest {
namespace {

constexpr uint64_t kFnvOffset = 0xCBF29CE484222325ull;
constexpr uint64_t kFnvPrime = 0x100000001B3ull;
constexpr uint32_t kFourCcDxt1 = 0x31545844;
constexpr uint32_t kFourCcDxt3 = 0x33545844;
constexpr uint32_t kFourCcDxt5 = 0x35545844;
constexpr uint32_t kFormatX8R8G8B8 = 22;
// Longer parent chains than this are taken as a loop.
constexpr int32_t kMaxParentDepth = 16;

// FNV-1a over the texel data of every level: whole rows of blocks for DXT
// rasters, the colour bytes of each texel otherwise (X8R8G8B8 has no alpha
// to compare). Two rasters with one hash hold the same data.
uint64_t RasterDataHash(game::RwRaster* raster) {
    const uint32_t format = game::RasterDirect3DFormat(raster);
    const bool compressed =
        format == kFourCcDxt1 || format == kFourCcDxt3 || format == kFourCcDxt5;
    const int blockBytes = format == kFourCcDxt1 ? 8 : 16;
    const int levels = game::RwRasterGetNumLevels(raster);
    const int width = raster->width;
    const int height = raster->height;
    const int texelBytes = raster->depth / 8;
    uint64_t hash = kFnvOffset;
    for (int level = 0; level < levels; ++level) {
        const uint8_t* pixels = game::LockRasterForRead(raster, level);
        if (!pixels) {
            break;
        }
        const int levelWidth = std::max(1, width >> level);
        const int levelHeight = std::max(1, height >> level);
        const int rows = compressed ? (levelHeight + 3) / 4 : levelHeight;
        const int rowBytes =
            compressed ? (levelWidth + 3) / 4 * blockBytes : levelWidth * texelBytes;
        for (int row = 0; row < rows; ++row) {
            const uint8_t* bytes = pixels + static_cast<ptrdiff_t>(row) * raster->stride;
            for (int i = 0; i < rowBytes; ++i) {
                if (format == kFormatX8R8G8B8 && i % 4 == 3) {
                    continue;
                }
                hash = (hash ^ bytes[i]) * kFnvPrime;
            }
        }
        game::UnlockRaster(raster);
    }
    return hash;
}

}  // namespace

Lines TextureLines(const game::RwTexDictionary* dictionary) {
    Lines textures;
    const game::RwLLLink* end = &dictionary->texturesInDict.link;
    for (const game::RwLLLink* link = end->next; link != end; link = link->next) {
        auto* texture = reinterpret_cast<game::RwTexture*>(
            reinterpret_cast<uint8_t*>(const_cast<game::RwLLLink*>(link)) -
            offsetof(game::RwTexture, inDictionary));
        game::RwRaster* raster = texture->raster;
        std::string line = Format("  texture %s %dx%d format=0x%02X levels=%d filter=0x%04X",
                                  texture->name, raster ? raster->width : 0,
                                  raster ? raster->height : 0, raster ? raster->format : 0,
                                  raster ? game::RwRasterGetNumLevels(raster) : 0,
                                  texture->filterAddressing & 0xFFFF);
        if (raster) {
            const uint64_t hash = RasterDataHash(raster);
            line += Format(" data=%08X%08X", static_cast<uint32_t>(hash >> 32),
                           static_cast<uint32_t>(hash));
        }
        textures.push_back(line);
    }
    return textures;
}

Lines DictionaryBlock(const char* label, int32_t txdIndex) {
    game::RwTexDictionary* dictionary = game::TxdDictionary(txdIndex);
    if (!dictionary) {
        return {Format("%s %d: not loaded", label, txdIndex)};
    }
    const Lines textures = TextureLines(dictionary);
    Lines lines = {Format("%s %d: %u textures", label, txdIndex,
                          static_cast<unsigned>(textures.size()))};
    lines.insert(lines.end(), textures.begin(), textures.end());
    // The dictionaries the engine searches after this one (TxdStoreFindCB).
    int32_t parent = game::TxdParentSlot(txdIndex);
    for (int32_t depth = 0; parent >= 0 && depth < kMaxParentDepth; ++depth) {
        game::RwTexDictionary* above = game::TxdDictionary(parent);
        const Lines inherited = above ? TextureLines(above) : Lines();
        lines.push_back(Format("parent %d: %u textures", parent,
                               static_cast<unsigned>(inherited.size())));
        lines.insert(lines.end(), inherited.begin(), inherited.end());
        parent = game::TxdParentSlot(parent);
    }
    return lines;
}

Lines TxdUsersLines(int32_t slot) {
    constexpr size_t kIdsPerLine = 100;
    Lines lines;
    size_t onLine = 0;
    for (int32_t id = 0; id < game::kTxdStreamingBase; ++id) {
        void* modelInfo = game::ModelInfo(id);
        if (!modelInfo) {
            continue;
        }
        for (int32_t txd = game::ModelTxdIndex(modelInfo), depth = 0;
             txd >= 0 && depth < kMaxParentDepth; txd = game::TxdParentSlot(txd), ++depth) {
            if (txd == slot) {
                if (lines.empty() || onLine == kIdsPerLine) {
                    lines.push_back("txd users ");
                    onLine = 0;
                }
                lines.back() += (onLine++ ? "," : "") + std::to_string(id);
                break;
            }
        }
    }
    return lines.empty() ? Lines{"txd users none"} : lines;
}

}  // namespace autotest
