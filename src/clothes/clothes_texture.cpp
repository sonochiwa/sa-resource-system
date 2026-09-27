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

std::vector<uint8_t> BuildTextureTxd(const std::vector<uint8_t>& png, const std::string& name) {
    texture::NativeTexture raster;
    texture::CacheCounters counters;
    if (!texture::BuildRaster(png, "none", false, raster, counters)) {
        return {};
    }
    raster.name = name.substr(0, kMaxTextureName);
    raster.filterAddressing = kFilterAddressing;
    return texture::WriteTxd({raster});
}

}  // namespace clothes
