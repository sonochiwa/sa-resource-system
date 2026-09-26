#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace texture {

// 8-bit RGBA pixels, rows top to bottom.
struct RgbaImage {
    int width = 0;
    int height = 0;
    // The file stores an alpha channel (grey+alpha, RGBA, or a palette or
    // colour key with tRNS); a raster built from it keeps alpha (format.md 10.1).
    bool alpha = false;
    std::vector<uint8_t> pixels;
};

// Decodes a PNG (8 or 16 bit, any colour type) or baseline JPEG.
bool DecodeImage(const uint8_t* data, size_t size, RgbaImage& image);

// Tells from the headers of a PNG or JPEG file, without decoding it, whether
// a raster built from it has alpha. False for other files.
bool PeekAlpha(const uint8_t* data, size_t size, bool& alpha);

// Box-filters the image to half size, at least 1x1.
RgbaImage HalfSize(const RgbaImage& image);

}  // namespace texture
