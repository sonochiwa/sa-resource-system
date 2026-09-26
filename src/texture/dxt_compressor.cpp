#include "texture/dxt_compressor.h"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace texture {
namespace {

constexpr int kBlockSide = 4;
constexpr int kBlockPixels = 16;
constexpr size_t kColourBlockSize = 8;
constexpr size_t kAlphaBlockSize = 8;
constexpr uint8_t kTransparentBelow = 128;

struct Pixel {
    int r, g, b, a;
};

using Block = std::array<Pixel, kBlockPixels>;

Block ReadBlock(const RgbaImage& image, int blockX, int blockY) {
    Block block{};
    for (int y = 0; y < kBlockSide; ++y) {
        for (int x = 0; x < kBlockSide; ++x) {
            const int sx = std::min(blockX * kBlockSide + x, image.width - 1);
            const int sy = std::min(blockY * kBlockSide + y, image.height - 1);
            const uint8_t* p =
                &image.pixels[(static_cast<size_t>(sy) * image.width + sx) * 4];
            block[static_cast<size_t>(y * kBlockSide + x)] = {p[0], p[1], p[2], p[3]};
        }
    }
    return block;
}

uint16_t Pack565(const Pixel& p) {
    const int r = (p.r * 31 + 127) / 255;
    const int g = (p.g * 63 + 127) / 255;
    const int b = (p.b * 31 + 127) / 255;
    return static_cast<uint16_t>(r << 11 | g << 5 | b);
}

Pixel Unpack565(uint16_t value) {
    const int r = value >> 11 & 31;
    const int g = value >> 5 & 63;
    const int b = value & 31;
    return {r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2, 255};
}

int Distance(const Pixel& a, const Pixel& b) {
    const int dr = a.r - b.r;
    const int dg = a.g - b.g;
    const int db = a.b - b.b;
    return dr * dr + dg * dg + db * db;
}

void WriteU16(uint8_t* out, uint16_t value) {
    out[0] = static_cast<uint8_t>(value);
    out[1] = static_cast<uint8_t>(value >> 8);
}

void WriteU32(uint8_t* out, uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        out[i] = static_cast<uint8_t>(value >> (8 * i));
    }
}

// The colour half of a block. threeColour selects the DXT1 mode with a
// transparent fourth entry, used for pixels flagged in transparent.
void EncodeColours(const Block& block, bool threeColour, const std::array<bool, 16>& transparent,
                   uint8_t* out) {
    int first = -1;
    int second = -1;
    int best = -1;
    for (int i = 0; i < kBlockPixels; ++i) {
        if (transparent[static_cast<size_t>(i)]) {
            continue;
        }
        for (int j = i; j < kBlockPixels; ++j) {
            if (transparent[static_cast<size_t>(j)]) {
                continue;
            }
            const int distance = Distance(block[static_cast<size_t>(i)],
                                          block[static_cast<size_t>(j)]);
            if (distance > best) {
                best = distance;
                first = i;
                second = j;
            }
        }
    }
    uint16_t c0 = first >= 0 ? Pack565(block[static_cast<size_t>(first)]) : 0;
    uint16_t c1 = second >= 0 ? Pack565(block[static_cast<size_t>(second)]) : c0;
    if (threeColour ? c0 > c1 : c0 < c1) {
        std::swap(c0, c1);
    }
    const Pixel p0 = Unpack565(c0);
    const Pixel p1 = Unpack565(c1);
    std::array<Pixel, 4> palette = {p0, p1, Pixel{}, Pixel{}};
    int entries = 4;
    if (c0 == c1) {
        entries = 1;
    } else if (threeColour) {
        palette[2] = {(p0.r + p1.r) / 2, (p0.g + p1.g) / 2, (p0.b + p1.b) / 2, 255};
        entries = 3;
    } else {
        palette[2] = {(2 * p0.r + p1.r) / 3, (2 * p0.g + p1.g) / 3, (2 * p0.b + p1.b) / 3, 255};
        palette[3] = {(p0.r + 2 * p1.r) / 3, (p0.g + 2 * p1.g) / 3, (p0.b + 2 * p1.b) / 3, 255};
    }
    uint32_t indices = 0;
    for (int i = 0; i < kBlockPixels; ++i) {
        uint32_t index = 3;
        if (!transparent[static_cast<size_t>(i)]) {
            index = 0;
            int nearest = Distance(block[static_cast<size_t>(i)], palette[0]);
            for (int e = 1; e < entries; ++e) {
                const int distance = Distance(block[static_cast<size_t>(i)],
                                              palette[static_cast<size_t>(e)]);
                if (distance < nearest) {
                    nearest = distance;
                    index = static_cast<uint32_t>(e);
                }
            }
        }
        indices |= index << (2 * i);
    }
    WriteU16(out, c0);
    WriteU16(out + 2, c1);
    WriteU32(out + 4, indices);
}

void EncodeExplicitAlpha(const Block& block, uint8_t* out) {
    for (int i = 0; i < kBlockPixels; i += 2) {
        const int low = (block[static_cast<size_t>(i)].a * 15 + 127) / 255;
        const int high = (block[static_cast<size_t>(i + 1)].a * 15 + 127) / 255;
        out[i / 2] = static_cast<uint8_t>(low | high << 4);
    }
}

// Eight interpolated alpha values between the block's maximum and minimum.
void EncodeInterpolatedAlpha(const Block& block, uint8_t* out) {
    int high = 0;
    int low = 255;
    for (const Pixel& pixel : block) {
        high = std::max(high, pixel.a);
        low = std::min(low, pixel.a);
    }
    std::array<int, 8> palette = {high, low};
    for (int i = 1; i < 7; ++i) {
        palette[static_cast<size_t>(i + 1)] = ((7 - i) * high + i * low) / 7;
    }
    uint64_t indices = 0;
    for (int i = 0; i < kBlockPixels; ++i) {
        uint64_t index = 0;
        int nearest = 256;
        for (int e = 0; e < (high == low ? 1 : 8); ++e) {
            const int distance = std::abs(block[static_cast<size_t>(i)].a -
                                          palette[static_cast<size_t>(e)]);
            if (distance < nearest) {
                nearest = distance;
                index = static_cast<uint64_t>(e);
            }
        }
        indices |= index << (3 * i);
    }
    out[0] = static_cast<uint8_t>(high);
    out[1] = static_cast<uint8_t>(low);
    for (int i = 0; i < 6; ++i) {
        out[2 + i] = static_cast<uint8_t>(indices >> (8 * i));
    }
}

}  // namespace

size_t DxtLevelSize(int width, int height, DxtFormat format) {
    const size_t blocks = static_cast<size_t>(std::max(1, (width + 3) / 4)) *
                          static_cast<size_t>(std::max(1, (height + 3) / 4));
    return blocks * (format == DxtFormat::kDxt1 ? kColourBlockSize
                                                : kColourBlockSize + kAlphaBlockSize);
}

std::vector<uint8_t> CompressDxt(const RgbaImage& image, DxtFormat format) {
    std::vector<uint8_t> out(DxtLevelSize(image.width, image.height, format));
    const int blocksWide = std::max(1, (image.width + 3) / 4);
    const int blocksHigh = std::max(1, (image.height + 3) / 4);
    uint8_t* cursor = out.data();
    for (int by = 0; by < blocksHigh; ++by) {
        for (int bx = 0; bx < blocksWide; ++bx) {
            const Block block = ReadBlock(image, bx, by);
            std::array<bool, 16> transparent{};
            bool anyTransparent = false;
            if (format == DxtFormat::kDxt1 && image.alpha) {
                for (int i = 0; i < kBlockPixels; ++i) {
                    transparent[static_cast<size_t>(i)] =
                        block[static_cast<size_t>(i)].a < kTransparentBelow;
                    anyTransparent = anyTransparent || transparent[static_cast<size_t>(i)];
                }
            }
            if (format == DxtFormat::kDxt3) {
                EncodeExplicitAlpha(block, cursor);
                cursor += kAlphaBlockSize;
            } else if (format == DxtFormat::kDxt5) {
                EncodeInterpolatedAlpha(block, cursor);
                cursor += kAlphaBlockSize;
            }
            EncodeColours(block, anyTransparent, transparent, cursor);
            cursor += kColourBlockSize;
        }
    }
    return out;
}

}  // namespace texture
