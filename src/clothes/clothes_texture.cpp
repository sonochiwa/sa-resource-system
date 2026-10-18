#include "clothes/clothes_texture.h"

#include "clothes/clothes_texture_sizes.h"
#include "texture/native_txd.h"
#include "texture/texture_cache.h"

namespace clothes {
namespace {

// rwFILTERNEAREST with wrap addressing on U and V, the value of every
// player.img texture; the builder's copies set their own filter.
constexpr uint32_t kFilterAddressing = 0x1101;

}  // namespace

std::vector<uint8_t> BuildTextureTxd(const std::vector<TextureFile>& files, std::string& error) {
    if (!CheckTextureSizes(files, error)) {
        return {};
    }
    std::vector<texture::NativeTexture> rasters;
    texture::CacheCounters counters;
    for (const TextureFile& file : files) {
        texture::NativeTexture raster;
        if (!texture::BuildRaster(file.png, nullptr, "none", false, raster, counters)) {
            error = file.name + ": the image cannot be decoded";
            return {};
        }
        raster.name = file.name;
        raster.filterAddressing = kFilterAddressing;
        rasters.push_back(std::move(raster));
    }
    return rasters.empty() ? std::vector<uint8_t>() : texture::WriteTxd(rasters);
}

}  // namespace clothes
