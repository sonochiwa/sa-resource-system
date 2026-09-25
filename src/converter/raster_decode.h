#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rw {
struct Raster;
}

// Base level of a librw raster as tightly packed 8-bit RGBA rows.
struct RgbaImage {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> pixels;
};

enum class DecodePath {
    Librw,
    PaletteExpansion,
};

bool DecodeRasterToRgba(rw::Raster* raster, RgbaImage& image, DecodePath& path,
                        std::string& error);
