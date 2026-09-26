#include "texture/raster_builder.h"

#include "core/log.h"
#include "game/rw_api.h"

namespace texture {
namespace {

constexpr int32_t kRasterDepth = 32;

// RenderWare's 32-bit D3D9 rasters are BGRA in memory.
bool FillLevel(game::RwRaster* raster, int level, const RgbaImage& image, bool alpha) {
    uint8_t* pixels = game::RwRasterLock(raster, static_cast<uint8_t>(level),
                                         game::kRasterLockWrite | game::kRasterLockNoFetch);
    if (!pixels) {
        return false;
    }
    const bool sizeMatches = raster->width == image.width && raster->height == image.height;
    if (sizeMatches) {
        for (int y = 0; y < image.height; ++y) {
            const uint8_t* source = &image.pixels[static_cast<size_t>(y) * image.width * 4];
            uint8_t* target = pixels + static_cast<size_t>(y) * raster->stride;
            for (int x = 0; x < image.width; ++x) {
                target[0] = source[2];
                target[1] = source[1];
                target[2] = source[0];
                target[3] = alpha ? source[3] : 255;
                source += 4;
                target += 4;
            }
        }
    }
    game::RwRasterUnlock(raster);
    return sizeMatches;
}

}  // namespace

game::RwRaster* CreateRaster(const RgbaImage& image, bool mipmaps) {
    const bool alpha = image.alpha;
    const int32_t format =
        game::kRasterTypeTexture | (alpha ? game::kRasterFormat8888 : game::kRasterFormat888);
    game::RwRaster* raster = mipmaps ? game::RwRasterCreate(image.width, image.height,
                                                            kRasterDepth,
                                                            format | game::kRasterFormatMipmap)
                                     : nullptr;
    if (raster) {
        const int levels = game::RwRasterGetNumLevels(raster);
        RgbaImage level = image;
        bool written = true;
        for (int i = 0; i < levels && written; ++i) {
            if (i > 0) {
                level = HalfSize(level);
            }
            written = FillLevel(raster, i, level, alpha);
        }
        if (written) {
            return raster;
        }
        core::Log("mip levels of a %dx%d raster could not be written", image.width,
                  image.height);
        game::RwRasterDestroy(raster);
    }

    // Without a mip chain the texture still shows, only less smoothly, so a
    // failed mipmapped raster falls back to a plain one.
    raster = game::RwRasterCreate(image.width, image.height, kRasterDepth, format);
    if (!raster || !FillLevel(raster, 0, image, alpha)) {
        core::Log("RwRasterCreate %dx%d failed", image.width, image.height);
        if (raster) {
            game::RwRasterDestroy(raster);
        }
        return nullptr;
    }
    return raster;
}

}  // namespace texture
