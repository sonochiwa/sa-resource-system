#include "anim/anp3_writer.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace anim {
namespace {

constexpr size_t kNameSize = 24;
constexpr float kRotationScale = 4096.0f;
constexpr float kTimeScale = 60.0f;
constexpr float kTranslationScale = 1024.0f;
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

// The 16-bit number of steps nearest to value * scale, halves away from
// zero; false when it is not finite or beyond 16 bits. A converted key sits
// on the grid and comes back exactly. Truncation and one exact subtraction
// round without the CRT, so the x87 precision the game leaves set (24 bits
// under Direct3D) changes nothing.
bool Steps(float value, float scale, int16_t& out) {
    const float scaled = value * scale;
    if (!(scaled > -32768.5f && scaled < 32767.5f)) {
        return false;
    }
    int32_t steps = static_cast<int32_t>(scaled);
    const float fraction = scaled - static_cast<float>(steps);
    if (fraction >= 0.5f) {
        ++steps;
    } else if (fraction <= -0.5f) {
        --steps;
    }
    out = static_cast<int16_t>(steps);
    return true;
}

bool FitsCompressed(const Sequence& sequence) {
    int16_t steps = 0;
    for (const Key& key : sequence.keys) {
        if (!Steps(key.time, kTimeScale, steps)) {
            return false;
        }
        for (int i = 0; sequence.translation && i < 3; ++i) {
            if (!Steps(key.translation[i], kTranslationScale, steps)) {
                return false;
            }
        }
        for (float value : key.rotation) {
            if (!Steps(value, kRotationScale, steps)) {
                return false;
            }
        }
    }
    return true;
}

// True when the clip asks for the compressed frame types but a key value
// does not fit them.
bool BeyondCompressedRange(const Clip& clip) {
    return !clip.uncompressed &&
           !std::all_of(clip.sequences.begin(), clip.sequences.end(), FitsCompressed);
}

void WriteKeys(const Sequence& sequence, bool compressed, Writer& writer) {
    for (const Key& key : sequence.keys) {
        if (compressed) {
            int16_t steps = 0;
            for (float value : key.rotation) {
                Steps(value, kRotationScale, steps);
                writer.I16(steps);
            }
            Steps(key.time, kTimeScale, steps);
            writer.I16(steps);
            for (int i = 0; sequence.translation && i < 3; ++i) {
                Steps(key.translation[i], kTranslationScale, steps);
                writer.I16(steps);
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
    const bool compressed = !clip.uncompressed && !BeyondCompressedRange(clip);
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

std::vector<std::string> ClipsBeyondCompressedRange(const Library& library) {
    std::vector<std::string> names;
    for (const Clip& clip : library.clips) {
        if (BeyondCompressedRange(clip)) {
            names.push_back(clip.name);
        }
    }
    return names;
}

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
