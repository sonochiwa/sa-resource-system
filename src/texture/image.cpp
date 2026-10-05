#include "texture/image.h"

#include "core/log.h"
#include "model/colour_space.h"

#include "stb_image.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstring>

namespace texture {
namespace {

constexpr int kChannels = 4;
constexpr int kColourChannels = 3;
constexpr double kByteMax = 255.0;
constexpr double kHalfByte = 127.5;

// A mip level in floating point: linear light for colour, -1..1 vectors for
// a normal map (unnormalised below the top level), stored values for data;
// alpha in 0..1.
struct Level {
    int width = 0;
    int height = 0;
    std::vector<double> values;
};

const std::array<double, 256>& LinearTable() {
    static const std::array<double, 256> table = [] {
        std::array<double, 256> values = {};
        for (size_t i = 0; i < values.size(); ++i) {
            values[i] = model::SrgbToLinear(static_cast<double>(i) / kByteMax);
        }
        return values;
    }();
    return table;
}

// The top level in floating point; normal vectors are made unit length.
Level Expand(const RgbaImage& image, TextureContent content) {
    Level level;
    level.width = image.width;
    level.height = image.height;
    level.values.resize(image.pixels.size());
    for (size_t i = 0; i + kChannels - 1 < image.pixels.size(); i += kChannels) {
        const uint8_t* texel = &image.pixels[i];
        double* out = &level.values[i];
        for (int c = 0; c < kColourChannels; ++c) {
            out[c] = content == TextureContent::kColour ? LinearTable()[texel[c]]
                     : content == TextureContent::kNormal
                         ? texel[c] / kHalfByte - 1.0
                         : texel[c] / kByteMax;
        }
        out[3] = texel[3] / kByteMax;
        if (content == TextureContent::kNormal) {
            const double length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
            for (int c = 0; length > 0.0 && c < kColourChannels; ++c) {
                out[c] /= length;
            }
        }
    }
    return level;
}

// The 2x2 mean of the level above, at least 1x1.
Level Halve(const Level& level) {
    Level half;
    half.width = std::max(1, level.width / 2);
    half.height = std::max(1, level.height / 2);
    half.values.resize(static_cast<size_t>(half.width) * static_cast<size_t>(half.height) *
                       kChannels);
    for (int y = 0; y < half.height; ++y) {
        const int y0 = std::min(y * 2, level.height - 1);
        const int y1 = std::min(y * 2 + 1, level.height - 1);
        for (int x = 0; x < half.width; ++x) {
            const int x0 = std::min(x * 2, level.width - 1);
            const int x1 = std::min(x * 2 + 1, level.width - 1);
            const size_t sources[4] = {
                (static_cast<size_t>(y0) * level.width + x0) * kChannels,
                (static_cast<size_t>(y0) * level.width + x1) * kChannels,
                (static_cast<size_t>(y1) * level.width + x0) * kChannels,
                (static_cast<size_t>(y1) * level.width + x1) * kChannels,
            };
            double* target = &half.values[(static_cast<size_t>(y) * half.width + x) * kChannels];
            for (int c = 0; c < kChannels; ++c) {
                double sum = 0.0;
                for (const size_t source : sources) {
                    sum += level.values[source + c];
                }
                target[c] = sum / 4.0;
            }
        }
    }
    return half;
}

// A level back in 8-bit RGBA; a normal is renormalised, and one that
// averaged out to nothing points straight up.
RgbaImage Narrow(const Level& level, TextureContent content, bool alpha) {
    RgbaImage image;
    image.width = level.width;
    image.height = level.height;
    image.alpha = alpha;
    image.pixels.resize(level.values.size());
    for (size_t i = 0; i + kChannels - 1 < level.values.size(); i += kChannels) {
        const double* texel = &level.values[i];
        uint8_t* out = &image.pixels[i];
        double normal[kColourChannels] = {0.0, 0.0, 1.0};
        if (content == TextureContent::kNormal) {
            const double length =
                std::sqrt(texel[0] * texel[0] + texel[1] * texel[1] + texel[2] * texel[2]);
            for (int c = 0; length > 0.0 && c < kColourChannels; ++c) {
                normal[c] = texel[c] / length;
            }
        }
        for (int c = 0; c < kColourChannels; ++c) {
            out[c] = content == TextureContent::kColour ? model::ToSrgb8(texel[c])
                     : content == TextureContent::kNormal
                         ? model::ToByte((normal[c] + 1.0) / 2.0)
                         : model::ToByte(texel[c]);
        }
        out[3] = model::ToByte(texel[3]);
    }
    return image;
}

}  // namespace

bool DecodeImage(const uint8_t* data, size_t size, RgbaImage& image) {
    if (size > static_cast<size_t>(INT_MAX)) {
        return false;
    }
    int channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(data, static_cast<int>(size), &image.width,
                                            &image.height, &channels, 4);
    // stb_image reports the channels of the file, a tRNS chunk counting as alpha.
    constexpr int kGreyAlpha = 2;
    constexpr int kRgba = 4;
    image.alpha = channels == kGreyAlpha || channels == kRgba;
    if (!pixels) {
        core::Log("image decoding failed: %s", stbi_failure_reason());
        return false;
    }
    const size_t bytes = static_cast<size_t>(image.width) * static_cast<size_t>(image.height) * 4;
    image.pixels.assign(pixels, pixels + bytes);
    stbi_image_free(pixels);
    return true;
}

bool PeekAlpha(const uint8_t* data, size_t size, bool& alpha) {
    static constexpr uint8_t kPngSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    constexpr size_t kColourTypeOffset = 25;
    constexpr uint8_t kGreyAlpha = 4;
    constexpr uint8_t kRgba = 6;
    constexpr size_t kChunkOverhead = 12;
    if (size >= 2 && data[0] == 0xFF && data[1] == 0xD8) {
        alpha = false;
        return true;
    }
    if (size <= kColourTypeOffset || std::memcmp(data, kPngSignature, sizeof(kPngSignature)) != 0) {
        return false;
    }
    const uint8_t colourType = data[kColourTypeOffset];
    alpha = colourType == kGreyAlpha || colourType == kRgba;
    // A tRNS chunk before the image data gives the other colour types alpha.
    for (size_t offset = sizeof(kPngSignature); !alpha && offset + kChunkOverhead <= size;) {
        const size_t length = static_cast<size_t>(data[offset]) << 24 |
                              static_cast<size_t>(data[offset + 1]) << 16 |
                              static_cast<size_t>(data[offset + 2]) << 8 | data[offset + 3];
        const char* type = reinterpret_cast<const char*>(data + offset + 4);
        if (std::memcmp(type, "IDAT", 4) == 0 || length > size - offset - kChunkOverhead) {
            break;
        }
        alpha = std::memcmp(type, "tRNS", 4) == 0;
        offset += length + kChunkOverhead;
    }
    return true;
}

bool PeekSize(const uint8_t* data, size_t size, int& width, int& height) {
    int channels = 0;
    return size <= static_cast<size_t>(INT_MAX) &&
           stbi_info_from_memory(data, static_cast<int>(size), &width, &height, &channels) != 0;
}

size_t FullMipCount(int width, int height) {
    size_t levels = 1;
    for (; width > 1 || height > 1; ++levels) {
        width = std::max(1, width / 2);
        height = std::max(1, height / 2);
    }
    return levels;
}

std::vector<RgbaImage> RasterLevels(const RgbaImage& image, bool mipmaps,
                                    TextureContent content) {
    std::vector<RgbaImage> levels = {image};
    if (mipmaps && FullMipCount(image.width, image.height) > 1) {
        Level level = Expand(image, content);
        while (level.width > 1 || level.height > 1) {
            level = Halve(level);
            levels.push_back(Narrow(level, content, image.alpha));
        }
    }
    if (content == TextureContent::kNormal) {
        for (RgbaImage& level : levels) {
            SwizzleNormalMap(level);
        }
    }
    return levels;
}

void SwizzleNormalMap(RgbaImage& image) {
    for (size_t i = 0; i + 3 < image.pixels.size(); i += 4) {
        uint8_t* pixel = &image.pixels[i];
        pixel[3] = pixel[0];
        pixel[0] = 255;
        pixel[2] = 0;
    }
    image.alpha = true;
}

}  // namespace texture
