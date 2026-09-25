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
    if (!pixels) {
        core::Log("image decoding failed: %s", stbi_failure_reason());
        return false;
    }
    const size_t bytes = static_cast<size_t>(image.width) * static_cast<size_t>(image.height) * 4;
    image.pixels.assign(pixels, pixels + bytes);
    stbi_image_free(pixels);
    return true;
}

bool HasTranslucentPixels(const RgbaImage& image) {
    for (size_t i = 3; i < image.pixels.size(); i += 4) {
        if (image.pixels[i] != 255) {
            return true;
        }
    }
    return false;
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

}  // namespace texture
