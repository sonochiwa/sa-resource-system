#include "converter/raster_decode.h"

#pragma warning(push, 3)
#include <rw.h>
#pragma warning(pop)

#include <cstring>

namespace {

constexpr int32_t kPixelFormatMask = 0x0F00;
constexpr size_t kPal4Entries = 32;
constexpr size_t kPal8Entries = 256;

bool ExpandPalette(rw::Raster* raster, RgbaImage& image, std::string& error) {
    const rw::d3d::D3dRaster* native = GETD3DRASTEREXT(raster);
    const uint8_t* palette = static_cast<const uint8_t*>(native->palette);
    if (palette == nullptr || native->bpp != 1) {
        error = "palettized raster without a palette or with " + std::to_string(native->bpp) +
                "-byte indices";
        return false;
    }
    const uint8_t* indices = raster->lock(0, rw::Raster::LOCKREAD);
    if (indices == nullptr) {
        error = "cannot lock the raster";
        return false;
    }
    // librw allocates 32 palette entries for PAL4 rasters, as the file stores them.
    const size_t entries = (raster->format & rw::Raster::PAL4) != 0 ? kPal4Entries : kPal8Entries;
    const bool opaque = (raster->format & kPixelFormatMask) == rw::Raster::C888;
    image.width = static_cast<uint32_t>(raster->width);
    image.height = static_cast<uint32_t>(raster->height);
    image.pixels.resize(size_t{image.width} * image.height * 4);
    bool inRange = true;
    for (uint32_t y = 0; y < image.height; ++y) {
        const uint8_t* row = indices + static_cast<size_t>(y) * raster->stride;
        uint8_t* out = image.pixels.data() + size_t{y} * image.width * 4;
        for (uint32_t x = 0; x < image.width; ++x, out += 4) {
            const size_t index = row[x];
            inRange = inRange && index < entries;
            std::memcpy(out, palette + (index < entries ? index : 0) * 4, 4);
            if (opaque) {
                out[3] = 0xFF;
            }
        }
    }
    raster->unlock(0);
    if (!inRange) {
        error = "palette index outside the palette";
    }
    return inRange;
}

bool ConvertWithLibrw(rw::Raster* raster, RgbaImage& image, std::string& error) {
    rw::Image* converted = raster->toImage();
    if (converted == nullptr) {
        error = "librw cannot convert this raster format to an image";
        return false;
    }
    converted->convertTo32();
    const bool ok = converted->depth == 32 && converted->pixels != nullptr;
    if (ok) {
        image.width = static_cast<uint32_t>(converted->width);
        image.height = static_cast<uint32_t>(converted->height);
        const size_t rowBytes = size_t{image.width} * 4;
        image.pixels.resize(rowBytes * image.height);
        for (uint32_t y = 0; y < image.height; ++y) {
            std::memcpy(image.pixels.data() + y * rowBytes,
                        converted->pixels + static_cast<size_t>(y) * converted->stride, rowBytes);
        }
    } else {
        error = "image depth is " + std::to_string(converted->depth) + " after RGBA conversion";
    }
    converted->destroy();
    return ok;
}

}

bool DecodeRasterToRgba(rw::Raster* raster, RgbaImage& image, DecodePath& path,
                        std::string& error) {
    const bool d3d = raster->platform == rw::PLATFORM_D3D8 || raster->platform == rw::PLATFORM_D3D9;
    const bool palettized = (raster->format & (rw::Raster::PAL4 | rw::Raster::PAL8)) != 0;
    // librw's d3d::rasterToImage runs the colour conversion over the one-byte
    // palette indices, which shifts every pixel and writes up to three bytes
    // past the image buffer, so palettized Direct3D rasters are expanded here.
    if (d3d && palettized) {
        path = DecodePath::PaletteExpansion;
        return ExpandPalette(raster, image, error);
    }
    path = DecodePath::Librw;
    return ConvertWithLibrw(raster, image, error);
}
