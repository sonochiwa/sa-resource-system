#include "texture/image.h"

#include "core/log.h"

#include "stb_image.h"

#include <algorithm>
#include <climits>
#include <cstring>

namespace texture {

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

RgbaImage HalfSize(const RgbaImage& image) {
    RgbaImage half;
    half.width = std::max(1, image.width / 2);
    half.height = std::max(1, image.height / 2);
    half.pixels.resize(static_cast<size_t>(half.width) * static_cast<size_t>(half.height) * 4);

    for (int y = 0; y < half.height; ++y) {
        const int y0 = std::min(y * 2, image.height - 1);
        const int y1 = std::min(y * 2 + 1, image.height - 1);
        for (int x = 0; x < half.width; ++x) {
            const int x0 = std::min(x * 2, image.width - 1);
            const int x1 = std::min(x * 2 + 1, image.width - 1);
            const size_t sources[4] = {
                (static_cast<size_t>(y0) * image.width + x0) * 4,
                (static_cast<size_t>(y0) * image.width + x1) * 4,
                (static_cast<size_t>(y1) * image.width + x0) * 4,
                (static_cast<size_t>(y1) * image.width + x1) * 4,
            };
            uint8_t* target = &half.pixels[(static_cast<size_t>(y) * half.width + x) * 4];
            for (int channel = 0; channel < 4; ++channel) {
                unsigned sum = 2;
                for (const size_t source : sources) {
                    sum += image.pixels[source + channel];
                }
                target[channel] = static_cast<uint8_t>(sum / 4);
            }
        }
    }
    return half;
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
