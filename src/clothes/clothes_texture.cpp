#include "clothes/clothes_texture.h"

#include "texture/native_txd.h"
#include "texture/texture_cache.h"

namespace clothes {
namespace {

// rwFILTERNEAREST with wrap addressing on U and V, the value of every
// player.img texture; the builder's copies set their own filter.
constexpr uint32_t kFilterAddressing = 0x1101;
constexpr size_t kMaxTextureName = 31;

}  // namespace

std::vector<uint8_t> BuildTextureTxd(const std::vector<TextureFile>& files) {
    std::vector<texture::NativeTexture> rasters;
    texture::CacheCounters counters;
    for (const TextureFile& file : files) {
        texture::NativeTexture raster;
        if (!texture::BuildRaster(file.png, nullptr, "none", false, raster, counters)) {
            return {};
        }
        raster.name = file.name.substr(0, kMaxTextureName);
        raster.filterAddressing = kFilterAddressing;
        rasters.push_back(std::move(raster));
    }
    return rasters.empty() ? std::vector<uint8_t>() : texture::WriteTxd(rasters);
}

}  // namespace clothes
