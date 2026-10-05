#include "texture/bcn_encoder.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace texture {
namespace {

constexpr int kTexels = 16;
constexpr uint8_t kAlphaThreshold = 128;
constexpr int kRefineSteps = 3;
constexpr int kPowerIterations = 8;
constexpr float kSingular = 1e-6f;

struct Colour {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
};

using Texels = std::array<std::array<uint8_t, 4>, kTexels>;
using Indices = std::array<uint8_t, kTexels>;

// Texels outside the image repeat its last row and column.
Texels FetchBlock(const RgbaImage& image, int blockX, int blockY) {
    Texels texels = {};
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const int sx = std::min(blockX * 4 + x, image.width - 1);
            const int sy = std::min(blockY * 4 + y, image.height - 1);
            const size_t offset = (static_cast<size_t>(sy) * image.width + sx) * 4;
            std::copy_n(&image.pixels[offset], 4, texels[static_cast<size_t>(y * 4 + x)].begin());
        }
    }
    return texels;
}

int QuantizeChannel(float value, int maximum) {
    const long level = std::lround(std::clamp(value, 0.0f, 255.0f) * maximum / 255.0f);
    return static_cast<int>(level);
}

uint16_t Pack565(int r, int g, int b) {
    return static_cast<uint16_t>(r << 11 | g << 5 | b);
}

uint16_t Quantize565(const Colour& c) {
    return Pack565(QuantizeChannel(c.r, 31), QuantizeChannel(c.g, 63), QuantizeChannel(c.b, 31));
}

int Expand5(int v) { return v << 3 | v >> 2; }
int Expand6(int v) { return v << 2 | v >> 4; }

Colour Expand565(uint16_t v) {
    return {static_cast<float>(Expand5(v >> 11 & 31)), static_cast<float>(Expand6(v >> 5 & 63)),
            static_cast<float>(Expand5(v & 31))};
}

Colour Mix(const Colour& a, const Colour& b, float wa, float wb, float total) {
    return {(a.r * wa + b.r * wb) / total, (a.g * wa + b.g * wb) / total,
            (a.b * wa + b.b * wb) / total};
}

float Distance(const Colour& a, const Colour& b) {
    const float r = a.r - b.r;
    const float g = a.g - b.g;
    const float b2 = a.b - b.b;
    return r * r + g * g + b2 * b2;
}

// The palette a decoder builds; the fourth entry of the three-colour mode is
// transparent black.
std::array<Colour, 4> Palette(uint16_t c0, uint16_t c1, bool threeColour) {
    const Colour a = Expand565(c0);
    const Colour b = Expand565(c1);
    if (threeColour) {
        return {a, b, Mix(a, b, 1.0f, 1.0f, 2.0f), Colour{}};
    }
    return {a, b, Mix(a, b, 2.0f, 1.0f, 3.0f), Mix(a, b, 1.0f, 2.0f, 3.0f)};
}

struct ColourBlock {
    std::array<Colour, kTexels> colours;
    // Texels that are not transparent in the three-colour mode.
    std::array<bool, kTexels> used;
    int count = 0;
    bool threeColour = false;
};

struct Fit {
    uint16_t c0 = 0;
    uint16_t c1 = 0;
    Indices indices = {};
    float error = 0.0f;
};

void AssignIndices(const ColourBlock& block, Fit& fit) {
    const std::array<Colour, 4> palette = Palette(fit.c0, fit.c1, block.threeColour);
    const int choices = block.threeColour ? 3 : 4;
    fit.error = 0.0f;
    for (size_t i = 0; i < kTexels; ++i) {
        if (!block.used[i]) {
            fit.indices[i] = 3;
            continue;
        }
        float best = Distance(block.colours[i], palette[0]);
        uint8_t index = 0;
        for (int c = 1; c < choices; ++c) {
            const float distance = Distance(block.colours[i], palette[static_cast<size_t>(c)]);
            if (distance < best) {
                best = distance;
                index = static_cast<uint8_t>(c);
            }
        }
        fit.indices[i] = index;
        fit.error += best;
    }
}

// The texels whose projections on the principal axis of the colours are
// smallest and largest.
void PrincipalExtremes(const ColourBlock& block, Colour& low, Colour& high) {
    Colour mean;
    for (size_t i = 0; i < kTexels; ++i) {
        if (block.used[i]) {
            mean.r += block.colours[i].r;
            mean.g += block.colours[i].g;
            mean.b += block.colours[i].b;
        }
    }
    const float n = static_cast<float>(block.count);
    mean = {mean.r / n, mean.g / n, mean.b / n};
    float cov[6] = {};
    for (size_t i = 0; i < kTexels; ++i) {
        if (!block.used[i]) {
            continue;
        }
        const float r = block.colours[i].r - mean.r;
        const float g = block.colours[i].g - mean.g;
        const float b = block.colours[i].b - mean.b;
        cov[0] += r * r;
        cov[1] += r * g;
        cov[2] += r * b;
        cov[3] += g * g;
        cov[4] += g * b;
        cov[5] += b * b;
    }
    float axis[3] = {1.0f, 1.0f, 1.0f};
    for (int step = 0; step < kPowerIterations; ++step) {
        const float x = cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2];
        const float y = cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2];
        const float z = cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2];
        const float length = std::max({std::fabs(x), std::fabs(y), std::fabs(z)});
        if (length < kSingular) {
            break;
        }
        axis[0] = x / length;
        axis[1] = y / length;
        axis[2] = z / length;
    }
    float lowest = 0.0f;
    float highest = 0.0f;
    bool first = true;
    for (size_t i = 0; i < kTexels; ++i) {
        if (!block.used[i]) {
            continue;
        }
        const Colour& c = block.colours[i];
        const float t = c.r * axis[0] + c.g * axis[1] + c.b * axis[2];
        if (first || t < lowest) {
            lowest = t;
            low = c;
        }
        if (first || t > highest) {
            highest = t;
            high = c;
        }
        first = false;
    }
}

// Least-squares endpoints for the current indices.
bool RefineEndpoints(const ColourBlock& block, Fit& fit) {
    static constexpr float kFour[4] = {1.0f, 0.0f, 2.0f / 3.0f, 1.0f / 3.0f};
    static constexpr float kThree[4] = {1.0f, 0.0f, 0.5f, 0.0f};
    const float* weights = block.threeColour ? kThree : kFour;
    float aa = 0.0f;
    float ab = 0.0f;
    float bb = 0.0f;
    Colour ax;
    Colour bx;
    for (size_t i = 0; i < kTexels; ++i) {
        if (!block.used[i]) {
            continue;
        }
        const float w = weights[fit.indices[i]];
        const float v = 1.0f - w;
        const Colour& c = block.colours[i];
        aa += w * w;
        ab += w * v;
        bb += v * v;
        ax = {ax.r + w * c.r, ax.g + w * c.g, ax.b + w * c.b};
        bx = {bx.r + v * c.r, bx.g + v * c.g, bx.b + v * c.b};
    }
    const float det = aa * bb - ab * ab;
    if (std::fabs(det) < kSingular) {
        return false;
    }
    const Colour a = {(ax.r * bb - bx.r * ab) / det, (ax.g * bb - bx.g * ab) / det,
                      (ax.b * bb - bx.b * ab) / det};
    const Colour b = {(bx.r * aa - ax.r * ab) / det, (bx.g * aa - ax.g * ab) / det,
                      (bx.b * aa - ax.b * ab) / det};
    Fit refined = fit;
    refined.c0 = Quantize565(a);
    refined.c1 = Quantize565(b);
    AssignIndices(block, refined);
    if (refined.error >= fit.error) {
        return false;
    }
    fit = refined;
    return true;
}

// For one 8-bit value, the endpoint levels whose two-thirds mix is closest.
struct SingleMatch {
    uint8_t first;
    uint8_t second;
};

std::array<SingleMatch, 256> SingleTable(int bits) {
    std::array<SingleMatch, 256> table = {};
    const int levels = 1 << bits;
    for (int value = 0; value < 256; ++value) {
        float best = 1e9f;
        for (int e0 = 0; e0 < levels; ++e0) {
            for (int e1 = 0; e1 < levels; ++e1) {
                const int x0 = bits == 5 ? Expand5(e0) : Expand6(e0);
                const int x1 = bits == 5 ? Expand5(e1) : Expand6(e1);
                const float error = std::fabs((2.0f * x0 + x1) / 3.0f - value);
                if (error < best) {
                    best = error;
                    table[static_cast<size_t>(value)] = {static_cast<uint8_t>(e0),
                                                         static_cast<uint8_t>(e1)};
                }
            }
        }
    }
    return table;
}

// A block of one colour: endpoints whose index-2 mix is closest to it.
Fit SingleColourFit(const ColourBlock& block, const Colour& colour) {
    static const std::array<SingleMatch, 256> kTable5 = SingleTable(5);
    static const std::array<SingleMatch, 256> kTable6 = SingleTable(6);
    const SingleMatch& r = kTable5[static_cast<size_t>(colour.r)];
    const SingleMatch& g = kTable6[static_cast<size_t>(colour.g)];
    const SingleMatch& b = kTable5[static_cast<size_t>(colour.b)];
    Fit fit;
    fit.c0 = Pack565(r.first, g.first, b.first);
    fit.c1 = Pack565(r.second, g.second, b.second);
    AssignIndices(block, fit);
    return fit;
}

Fit FitColours(const ColourBlock& block) {
    Colour low;
    Colour high;
    PrincipalExtremes(block, low, high);
    Fit fit;
    fit.c0 = Quantize565(high);
    fit.c1 = Quantize565(low);
    AssignIndices(block, fit);
    for (int step = 0; step < kRefineSteps && RefineEndpoints(block, fit); ++step) {
    }
    bool single = true;
    size_t first = 0;
    while (!block.used[first]) {
        ++first;
    }
    for (size_t i = first + 1; i < kTexels && single; ++i) {
        single = !block.used[i] || Distance(block.colours[i], block.colours[first]) == 0.0f;
    }
    if (single && !block.threeColour) {
        const Fit matched = SingleColourFit(block, block.colours[first]);
        if (matched.error < fit.error) {
            fit = matched;
        }
    }
    return fit;
}

// The four-colour mode needs c0 > c1 and the three-colour mode c0 <= c1;
// swapping the endpoints swaps index 0 with 1 and, with four colours, 2 with 3.
void OrderEndpoints(bool threeColour, Fit& fit) {
    const bool swap = threeColour ? fit.c0 > fit.c1 : fit.c0 < fit.c1;
    if (swap) {
        std::swap(fit.c0, fit.c1);
        for (uint8_t& index : fit.indices) {
            if (index < 2) {
                index ^= 1;
            } else if (!threeColour) {
                index = static_cast<uint8_t>(index ^ 1);
            }
        }
    }
    if (!threeColour && fit.c0 == fit.c1) {
        fit.indices.fill(0);
    }
}

void WriteColourBlock(const Texels& texels, bool allowTransparent, uint8_t* out) {
    ColourBlock block;
    for (size_t i = 0; i < kTexels; ++i) {
        const auto& t = texels[i];
        block.colours[i] = {static_cast<float>(t[0]), static_cast<float>(t[1]),
                            static_cast<float>(t[2])};
        block.used[i] = !allowTransparent || t[3] >= kAlphaThreshold;
        block.count += block.used[i] ? 1 : 0;
    }
    block.threeColour = block.count < kTexels;
    Fit fit;
    if (block.count == 0) {
        fit.indices.fill(3);
    } else {
        fit = FitColours(block);
        OrderEndpoints(block.threeColour, fit);
    }
    uint32_t bits = 0;
    for (size_t i = 0; i < kTexels; ++i) {
        bits |= static_cast<uint32_t>(fit.indices[i] & 3) << (2 * i);
    }
    out[0] = static_cast<uint8_t>(fit.c0);
    out[1] = static_cast<uint8_t>(fit.c0 >> 8);
    out[2] = static_cast<uint8_t>(fit.c1);
    out[3] = static_cast<uint8_t>(fit.c1 >> 8);
    for (int i = 0; i < 4; ++i) {
        out[4 + i] = static_cast<uint8_t>(bits >> (8 * i));
    }
}

void WriteExplicitAlpha(const Texels& texels, uint8_t* out) {
    for (size_t i = 0; i < kTexels; i += 2) {
        const int low = (texels[i][3] * 15 + 127) / 255;
        const int high = (texels[i + 1][3] * 15 + 127) / 255;
        out[i / 2] = static_cast<uint8_t>(low | high << 4);
    }
}

// Alpha palette of a BC3 block: eight values when a0 > a1, else six plus 0
// and 255.
std::array<int, 8> AlphaPalette(int a0, int a1) {
    std::array<int, 8> palette = {a0, a1, 0, 0, 0, 0, 0, 255};
    if (a0 > a1) {
        for (int i = 1; i < 7; ++i) {
            palette[static_cast<size_t>(i + 1)] = ((7 - i) * a0 + i * a1) / 7;
        }
    } else {
        for (int i = 1; i < 5; ++i) {
            palette[static_cast<size_t>(i + 1)] = ((5 - i) * a0 + i * a1) / 5;
        }
        palette[6] = 0;
    }
    return palette;
}

int AlphaIndices(const Texels& texels, int a0, int a1, std::array<uint8_t, kTexels>& indices) {
    const std::array<int, 8> palette = AlphaPalette(a0, a1);
    int error = 0;
    for (size_t i = 0; i < kTexels; ++i) {
        int best = 1 << 20;
        for (size_t p = 0; p < palette.size(); ++p) {
            const int d = texels[i][3] - palette[p];
            if (d * d < best) {
                best = d * d;
                indices[i] = static_cast<uint8_t>(p);
            }
        }
        error += best;
    }
    return error;
}

void WriteInterpolatedAlpha(const Texels& texels, uint8_t* out) {
    int low = 255;
    int high = 0;
    int innerLow = 255;
    int innerHigh = 0;
    for (const auto& texel : texels) {
        const int a = texel[3];
        low = std::min(low, a);
        high = std::max(high, a);
        if (a != 0 && a != 255) {
            innerLow = std::min(innerLow, a);
            innerHigh = std::max(innerHigh, a);
        }
    }
    int a0 = high;
    int a1 = low;
    std::array<uint8_t, kTexels> indices = {};
    int error = AlphaIndices(texels, a0, a1, indices);
    if (innerLow <= innerHigh && error > 0) {
        std::array<uint8_t, kTexels> sixIndices = {};
        const int sixError = AlphaIndices(texels, innerLow, innerHigh, sixIndices);
        if (sixError < error) {
            a0 = innerLow;
            a1 = innerHigh;
            indices = sixIndices;
        }
    }
    out[0] = static_cast<uint8_t>(a0);
    out[1] = static_cast<uint8_t>(a1);
    uint64_t bits = 0;
    for (size_t i = 0; i < kTexels; ++i) {
        bits |= static_cast<uint64_t>(indices[i]) << (3 * i);
    }
    for (int i = 0; i < 6; ++i) {
        out[2 + i] = static_cast<uint8_t>(bits >> (8 * i));
    }
}

}  // namespace

std::vector<uint8_t> EncodeLevel(const RgbaImage& image, BlockFormat format, bool bc1Alpha) {
    const int blocksX = (image.width + 3) / 4;
    const int blocksY = (image.height + 3) / 4;
    const size_t blockSize = format == BlockFormat::kBc1 ? 8 : 16;
    std::vector<uint8_t> bytes(static_cast<size_t>(blocksX) * blocksY * blockSize);
    uint8_t* out = bytes.data();
    for (int by = 0; by < blocksY; ++by) {
        for (int bx = 0; bx < blocksX; ++bx) {
            const Texels texels = FetchBlock(image, bx, by);
            if (format == BlockFormat::kBc2) {
                WriteExplicitAlpha(texels, out);
                out += 8;
            } else if (format == BlockFormat::kBc3) {
                WriteInterpolatedAlpha(texels, out);
                out += 8;
            }
            WriteColourBlock(texels, format == BlockFormat::kBc1 && bc1Alpha, out);
            out += 8;
        }
    }
    return bytes;
}

BlockImage EncodeLevels(const std::vector<RgbaImage>& levels, BlockFormat format) {
    BlockImage blocks;
    blocks.format = format;
    blocks.alpha = format == BlockFormat::kBc1 && levels.front().alpha;
    blocks.width = levels.front().width;
    blocks.height = levels.front().height;
    for (const RgbaImage& level : levels) {
        blocks.levels.push_back(EncodeLevel(level, format, blocks.alpha));
    }
    return blocks;
}

}  // namespace texture
