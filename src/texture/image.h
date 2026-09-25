#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace texture {

// 8-bit RGBA pixels, rows top to bottom.
struct RgbaImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;
};

// Decodes a PNG (8 or 16 bit, any colour type) or baseline JPEG.
bool DecodeImage(const uint8_t* data, size_t size, RgbaImage& image);

bool HasTranslucentPixels(const RgbaImage& image);

// Box-filters the image to half size, at least 1x1.
RgbaImage HalfSize(const RgbaImage& image);

}  // namespace texture
