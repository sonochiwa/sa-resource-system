#include "anim/anp3_writer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace anim {
namespace {

constexpr size_t kNameSize = 24;
constexpr float kRotationScale = 4096.0f;
constexpr float kTimeScale = 60.0f;
constexpr float kTranslationScale = 1024.0f;
constexpr float kGridTolerance = 0.1f;
constexpr float kSnapTolerance = 1e-3f;
// ANP3 frame types.
constexpr uint32_t kFrameRotation = 1;
constexpr uint32_t kFrameRotationTranslation = 2;
constexpr uint32_t kFrameCompressed = 3;
constexpr uint32_t kFrameCompressedTranslation = 4;
constexpr uint32_t kClipCompressed = 1;
constexpr size_t kCompressedSize = 10;
constexpr size_t kCompressedTranslationSize = 16;
constexpr size_t kFloatSize = 20;
constexpr size_t kFloatTranslationSize = 32;

class Writer {
public:
    void U32(uint32_t value) { Raw(&value, sizeof(value)); }
    void I16(int16_t value) { Raw(&value, sizeof(value)); }
    void F32(float value) { Raw(&value, sizeof(value)); }
    void Name(const std::string& name) {
        char field[kNameSize] = {};
        std::memcpy(field, name.data(), std::min(name.size(), kNameSize - 1));
        Raw(field, kNameSize);
    }
    void Raw(const void* data, size_t size) {
        const auto* bytes = static_cast<const uint8_t*>(data);
        out.insert(out.end(), bytes, bytes + size);
    }
    std::vector<uint8_t> out;
};

bool FitsShort(float value, float scale) {
    const float scaled = std::round(value * scale);
    return std::isfinite(scaled) && scaled >= -32768.0f && scaled <= 32767.0f;
}

bool FitsCompressed(const Clip& clip) {
    if (clip.uncompressed) {
        return false;
    }
    for (const Sequence& sequence : clip.sequences) {
        for (const Key& key : sequence.keys) {
            if (!FitsShort(key.time, kTimeScale)) {
                return false;
            }
            for (int i = 0; sequence.translation && i < 3; ++i) {
                if (!FitsShort(key.translation[i], kTranslationScale)) {
                    return false;
                }
            }
            for (int i = 0; i < 4; ++i) {
                if (!FitsShort(key.rotation[i], kRotationScale)) {
                    return false;
                }
            }
        }
    }
    return true;
}

int16_t Clamp(int32_t value) {
    return static_cast<int16_t>(std::max(-32768, std::min(32767, value)));
}

// How the game's ANPK loader turns float values into the 16-bit ones:
// truncation. A value within a thousandth of a step of the grid is taken as
// that grid point, since normalisation in the converter moves exact values
// such as 0.5 just below it.
int16_t Truncate(float value, float scale) {
    const float scaled = value * scale;
    const float nearest = std::round(scaled);
    if (std::fabs(scaled - nearest) < kSnapTolerance) {
        return Clamp(static_cast<int32_t>(nearest));
    }
    return Clamp(static_cast<int32_t>(scaled));
}

// A time on the 1/60 s grid (within a tenth of a frame, which covers the
// 1 ms the converter adds to a repeated time) is that frame; any other time
// is converted as the game's ANPK loader does, (int)(t * 60 + 0.5).
int16_t QuantiseTime(float time) {
    const float frames = time * kTimeScale;
    const float nearest = std::round(frames);
    if (std::fabs(frames - nearest) < kGridTolerance) {
        return Clamp(static_cast<int32_t>(nearest));
    }
    return Clamp(static_cast<int32_t>(frames + 0.5f));
}

// True when normalising the stored rotation q / 4096 the way the converter
// does (length in double, each component rounded to float) gives v.
bool NormalisesTo(const int32_t* q, const float* v) {
    float stored[4];
    double squared = 0.0;
    for (int i = 0; i < 4; ++i) {
        stored[i] = static_cast<float>(q[i]) * (1.0f / kRotationScale);
        squared += static_cast<double>(stored[i]) * stored[i];
    }
    if (squared == 0.0) {
        return false;
    }
    const double length = std::sqrt(squared);
    for (int i = 0; i < 4; ++i) {
        if (static_cast<float>(stored[i] / length) != v[i]) {
            return false;
        }
    }
    return true;
}

// A compressed rotation. The converter writes stored rotations normalised,
// which moves most of them off the 1/4096 grid; the stored value is the grid
// point next to the rounded one whose normalisation is exactly the key, the
// one nearest unit length when several are. A key no grid point reproduces
// came from floats (an ANPK file or an editor) and is truncated as the
// game's ANPK loader does.
void QuantiseRotation(const float* v, int16_t* out) {
    int32_t base[4];
    for (int i = 0; i < 4; ++i) {
        base[i] = std::lround(v[i] * kRotationScale);
    }
    int32_t best[4] = {base[0], base[1], base[2], base[3]};
    bool found = NormalisesTo(base, v);
    if (!found) {
        double bestError = -1.0;
        for (int n = 0; n < 81; ++n) {
            int32_t candidate[4];
            int rest = n;
            for (int i = 0; i < 4; ++i, rest /= 3) {
                candidate[i] = base[i] + rest % 3 - 1;
            }
            if (!NormalisesTo(candidate, v)) {
                continue;
            }
            double squared = 0.0;
            for (int i = 0; i < 4; ++i) {
                squared += static_cast<double>(candidate[i]) * candidate[i];
            }
            const double error = std::fabs(squared - kRotationScale * kRotationScale);
            if (bestError < 0.0 || error < bestError) {
                bestError = error;
                std::memcpy(best, candidate, sizeof(best));
                found = true;
            }
        }
    }
    for (int i = 0; i < 4; ++i) {
        out[i] = found ? Clamp(best[i]) : Truncate(v[i], kRotationScale);
    }
}

void WriteKeys(const Sequence& sequence, bool compressed, Writer& writer) {
    for (const Key& key : sequence.keys) {
        if (compressed) {
            int16_t rotation[4];
            QuantiseRotation(key.rotation, rotation);
            for (int16_t value : rotation) {
                writer.I16(value);
            }
            writer.I16(QuantiseTime(key.time));
            for (int i = 0; sequence.translation && i < 3; ++i) {
                writer.I16(Truncate(key.translation[i], kTranslationScale));
            }
            continue;
        }
        for (float value : key.rotation) {
            writer.F32(value);
        }
        writer.F32(key.time);
        for (int i = 0; sequence.translation && i < 3; ++i) {
            writer.F32(key.translation[i]);
        }
    }
}

size_t FrameSize(bool compressed, bool translation) {
    if (compressed) {
        return translation ? kCompressedTranslationSize : kCompressedSize;
    }
    return translation ? kFloatTranslationSize : kFloatSize;
}

void WriteClip(const Clip& clip, Writer& writer) {
    const bool compressed = FitsCompressed(clip);
    size_t frameBytes = 0;
    for (const Sequence& sequence : clip.sequences) {
        frameBytes += sequence.keys.size() * FrameSize(compressed, sequence.translation);
    }
    writer.Name(clip.name);
    writer.U32(static_cast<uint32_t>(clip.sequences.size()));
    writer.U32(static_cast<uint32_t>(frameBytes));
    writer.U32(compressed ? kClipCompressed : 0);
    for (const Sequence& sequence : clip.sequences) {
        writer.Name(sequence.name);
        if (compressed) {
            writer.U32(sequence.translation ? kFrameCompressedTranslation : kFrameCompressed);
        } else {
            writer.U32(sequence.translation ? kFrameRotationTranslation : kFrameRotation);
        }
        writer.U32(static_cast<uint32_t>(sequence.keys.size()));
        writer.U32(static_cast<uint32_t>(sequence.boneTag));
        WriteKeys(sequence, compressed, writer);
    }
}

}  // namespace

bool WriteAnp3(const Library& library, std::vector<uint8_t>& out, std::string& error) {
    for (const Clip& clip : library.clips) {
        for (const Sequence& sequence : clip.sequences) {
            if (sequence.name.size() >= kNameSize) {
                error = clip.name + ": node name " + sequence.name +
                        " is longer than 23 characters";
                return false;
            }
        }
    }
    Writer writer;
    writer.Raw("ANP3", 4);
    writer.U32(0);
    writer.Name(library.name);
    writer.U32(static_cast<uint32_t>(library.clips.size()));
    for (const Clip& clip : library.clips) {
        WriteClip(clip, writer);
    }
    const uint32_t size = static_cast<uint32_t>(writer.out.size() - 8);
    std::memcpy(writer.out.data() + 4, &size, sizeof(size));
    out = std::move(writer.out);
    return true;
}

}  // namespace anim
