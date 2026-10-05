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
    // colour key with tRNS); a raster built from it keeps alpha (format.md 13.1).
    bool alpha = false;
    std::vector<uint8_t> pixels;
};

// What a texture's texels hold, which decides how its mip levels average
// them (format.md 13.2).
enum class TextureContent {
    // sRGB colour: red, green and blue are averaged in linear light.
    kColour,
    // Linear values (metallic-roughness, occlusion): averaged as stored.
    kData,
    // A tangent-space normal map: the vectors are averaged and renormalised.
    kNormal,
};

// Decodes a PNG (8 or 16 bit, any colour type; a 16-bit sample keeps its
// high byte) or baseline JPEG.
bool DecodeImage(const uint8_t* data, size_t size, RgbaImage& image);

// Tells from the headers of a PNG or JPEG file, without decoding it, whether
// a raster built from it has alpha. False for other files.
bool PeekAlpha(const uint8_t* data, size_t size, bool& alpha);

// The width and height from the headers of a PNG or JPEG file, without
// decoding it. False for other files.
bool PeekSize(const uint8_t* data, size_t size, int& width, int& height);

// The number of levels of a full mip chain: down to 1x1, each level half the
// size of the one above, at least 1.
size_t FullMipCount(int width, int height);

// The levels a raster stores: the image, then with mipmaps every smaller
// level of the full chain, each texel the mean of the 2x2 texels above it
// (at an odd size the last row or column is left out, at a size of 1 the
// texel repeats), as the content says; alpha is averaged as stored. A
// normal map's levels are then swizzled (SwizzleNormalMap).
std::vector<RgbaImage> RasterLevels(const RgbaImage& image, bool mipmaps,
                                    TextureContent content);

// Moves a tangent-space normal map into the layout the PBR shader reads
// (format.md 13.2): X from red into alpha, Y kept in green, red 255 and blue
// 0, so DXT5 keeps X in its interpolated alpha block and Y in the six-bit
// green channel, and the shader's X = red x alpha also reads an unswizzled
// image without alpha. The image then has alpha.
void SwizzleNormalMap(RgbaImage& image);

}  // namespace texture
