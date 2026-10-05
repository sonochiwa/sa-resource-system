#include "texture_rule_tests.h"

#include "converter/convert/colour_space.h"
#include "model/colour_space.h"
#include "test_support.h"
#include "texture/bcn_encoder.h"
#include "texture/cache_key.h"
#include "texture/image.h"
#include "texture/texture_cache.h"
#include "texture_tests.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace tests {
namespace {

void AppendBigEndian(std::string& out, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<char>(value >> shift & 0xFF));
    }
}

uint32_t Crc32(const std::string& data) {
    uint32_t crc = 0xFFFFFFFFu;
    for (const char c : data) {
        crc ^= static_cast<uint8_t>(c);
        for (int bit = 0; bit < 8; ++bit) {
            crc = crc & 1 ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
        }
    }
    return ~crc;
}

std::string PngChunk(const char* type, const std::string& data) {
    std::string chunk;
    AppendBigEndian(chunk, static_cast<uint32_t>(data.size()));
    const std::string body = std::string(type, 4) + data;
    chunk += body;
    AppendBigEndian(chunk, Crc32(body));
    return chunk;
}

// An 8-bit RGBA PNG with stored (uncompressed) deflate blocks.
std::string RgbaPng(int width, int height, const std::vector<uint8_t>& rgba) {
    std::string raw;
    const size_t row = static_cast<size_t>(width) * 4;
    for (int y = 0; y < height; ++y) {
        raw.push_back('\0');
        raw.append(reinterpret_cast<const char*>(rgba.data()) + y * row, row);
    }
    std::string zlib = "\x78\x01";
    constexpr size_t kStoredBlock = 65535;
    for (size_t at = 0; at < raw.size(); at += kStoredBlock) {
        const size_t length = std::min(kStoredBlock, raw.size() - at);
        zlib.push_back(at + length == raw.size() ? '\x01' : '\0');
        zlib.push_back(static_cast<char>(length & 0xFF));
        zlib.push_back(static_cast<char>(length >> 8));
        zlib.push_back(static_cast<char>(~length & 0xFF));
        zlib.push_back(static_cast<char>(~length >> 8 & 0xFF));
        zlib.append(raw, at, length);
    }
    uint32_t a = 1;
    uint32_t b = 0;
    for (const char c : raw) {
        a = (a + static_cast<uint8_t>(c)) % 65521;
        b = (b + a) % 65521;
    }
    AppendBigEndian(zlib, b << 16 | a);
    std::string header;
    AppendBigEndian(header, static_cast<uint32_t>(width));
    AppendBigEndian(header, static_cast<uint32_t>(height));
    header.append("\x08\x06\0\0\0", 5);
    return std::string("\x89PNG\r\n\x1A\n", 8) + PngChunk("IHDR", header) +
           PngChunk("IDAT", zlib) + PngChunk("IEND", std::string());
}

std::string SolidPng(int width, int height, uint8_t r, uint8_t g, uint8_t b) {
    std::vector<uint8_t> rgba;
    for (int i = 0; i < width * height; ++i) {
        rgba.insert(rgba.end(), {r, g, b, 255});
    }
    return RgbaPng(width, height, rgba);
}

std::vector<uint8_t> Bytes(const std::string& text) {
    return std::vector<uint8_t>(text.begin(), text.end());
}

texture::RgbaImage Image(int width, int height, std::vector<uint8_t> pixels) {
    texture::RgbaImage image;
    image.width = width;
    image.height = height;
    image.alpha = true;
    image.pixels = std::move(pixels);
    return image;
}

// format.md 5.7: one sRGB curve for glTF colours and the PBR shading.
void TestColourCurve() {
    bool exact = true;
    bool shared = true;
    for (int b = 0; b < 256; ++b) {
        const double linear = model::SrgbToLinear(b / 255.0);
        exact = exact && model::ToSrgb8(linear) == b;
        shared = shared && convert::ToLinear(static_cast<uint8_t>(b)) == linear;
    }
    Check(exact, "every sRGB byte survives the curve and its inverse");
    Check(shared, "the converter decodes sRGB bytes with the loader's curve");
    Check(std::abs(model::SrgbToLinear(0.5) - 0.21404114048223255) < 1e-12,
          "sRGB 0.5 is linear 0.214, the exact curve rather than a 2.2 power");
    Check(model::SrgbToLinear(-0.25) == 0.0 && model::SrgbToLinear(1.25) > 1.0,
          "negative values are 0, values above 1 follow the curve");
}

// format.md 13.2: colour mip levels average in linear light, data as
// stored, normal maps as renormalised vectors before the swizzle.
void TestMipLevels() {
    Check(texture::FullMipCount(8, 8) == 4 && texture::FullMipCount(5, 3) == 3 &&
              texture::FullMipCount(1, 1) == 1,
          "a full mip chain runs down to 1x1");
    const texture::RgbaImage checker =
        Image(2, 2, {0, 0, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 0, 0, 0, 0});
    const auto colour = texture::RasterLevels(checker, true, texture::TextureContent::kColour);
    Check(colour.size() == 2 && colour[1].pixels[0] == 188 && colour[1].pixels[3] == 128,
          "black and white average to sRGB 188 (linear 0.5), alpha as stored");
    const auto data = texture::RasterLevels(checker, true, texture::TextureContent::kData);
    Check(data.size() == 2 && data[1].pixels[0] == 128, "data averages as stored");
    Check(texture::RasterLevels(checker, false, texture::TextureContent::kColour).size() == 1,
          "without mipmaps the raster has one level");
    const texture::RgbaImage normals = Image(2, 1, {255, 128, 128, 255, 128, 128, 255, 255});
    const auto normal = texture::RasterLevels(normals, true, texture::TextureContent::kNormal);
    const uint8_t* top = normal[0].pixels.data();
    const uint8_t* mean = normal[1].pixels.data();
    Check(normal.size() == 2 && top[3] == 255 && top[0] == 255 && top[2] == 0,
          "normal map levels are swizzled: X in alpha, red 255, blue 0");
    Check(std::abs(mean[3] - 218) <= 1 && std::abs(mean[1] - 128) <= 1,
          "+X and +Z average to the unit vector between them, not to a shorter one");
}

// The encoder's output for these images, as cached entries hold it.
std::string EncoderDigest() {
    std::vector<uint8_t> pixels;
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            pixels.insert(pixels.end(),
                          {static_cast<uint8_t>(x * 32), static_cast<uint8_t>(y * 32),
                           static_cast<uint8_t>((x + y) * 16), static_cast<uint8_t>(x * y * 4)});
        }
    }
    const texture::RgbaImage image = Image(8, 8, pixels);
    std::string all;
    const struct {
        texture::BlockFormat format;
        texture::TextureContent content;
    } runs[] = {{texture::BlockFormat::kBc1, texture::TextureContent::kColour},
                {texture::BlockFormat::kBc2, texture::TextureContent::kData},
                {texture::BlockFormat::kBc3, texture::TextureContent::kColour},
                {texture::BlockFormat::kBc3, texture::TextureContent::kNormal}};
    for (const auto& run : runs) {
        const texture::BlockImage blocks =
            texture::EncodeLevels(texture::RasterLevels(image, true, run.content), run.format);
        for (const std::vector<uint8_t>& level : blocks.levels) {
            all.append(reinterpret_cast<const char*>(level.data()), level.size());
        }
    }
    return texture::ContentHash(reinterpret_cast<const uint8_t*>(all.data()), all.size());
}

// The texture cache names entries with the encoder version; this pins the
// output of the current version, so changing it needs a new version.
void TestEncoderVersion() {
    const std::string digest = EncoderDigest();
    Check(texture::kEncoderVersion == 2 &&
              digest == "e04e18e50f4f2b33a74306c8958dae0f2b5bcd81bad6c69e5e36e90c08eac857",
          "the encoder writes what version 2 wrote; a change bumps kEncoderVersion and this "
          "digest (now " + digest + ")");
    Check(texture::CacheFileName("ab", "bc3n", true, 2) == "ab.bc3n.v2.dds" &&
              texture::CacheFileName("ab", "bc1", false, 2) == "ab.bc1.nomips.v2.dds",
          "cache entries carry the encoder version in their names");
}

// format.md 13.1, 13.2: a DDS that stands for the PNG first, then the whole
// block check, then the cache or the encoder.
void TestRasterOrder() {
    const std::string odd = SolidPng(6, 6, 200, 10, 10);
    const std::string hash =
        texture::ContentHash(reinterpret_cast<const uint8_t*>(odd.data()), odd.size());
    texture::NativeTexture raster;
    texture::CacheCounters counters;
    Check(texture::BuildRaster(Bytes(odd), nullptr, "bc1", false, raster, counters) &&
              !raster.compressed && counters.uncompressed == 1,
          "a 6x6 image without a DDS stays uncompressed");
    const std::vector<uint8_t> dds = Bytes(TestDds(6, 6, false, hash));
    counters = {};
    Check(texture::BuildRaster(Bytes(odd), &dds, "bc1", false, raster, counters) &&
              raster.compressed && counters.carried == 1,
          "the DDS of a 6x6 image is taken before the whole-block check");
    counters = {};
    Check(texture::BuildRaster(Bytes(SolidPng(8, 8, 1, 2, 3)), nullptr, "bc1", true, raster,
                               counters) &&
              raster.compressed && raster.levels.size() == 4,
          "an 8x8 image is compressed with its full mip chain");
}

}  // namespace

void RunTextureRuleTests() {
    std::printf("texture rules\n");
    TestColourCurve();
    TestMipLevels();
    TestEncoderVersion();
    TestRasterOrder();
}

}  // namespace tests
