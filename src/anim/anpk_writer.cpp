#include "anim/anpk_writer.h"

#include "anim/anp3_writer.h"

#include <cstring>

namespace anim {
namespace {

// ANIM section: name[28], key count, two unused fields and the bone tag; the
// game reads the tag only from a section of exactly this size.
constexpr size_t kObjectNameSize = 28;
constexpr uint32_t kObjectSize = 44;
constexpr size_t kMaxClipName = 23;

class Writer {
public:
    void U32(uint32_t value) { Raw(&value, sizeof(value)); }
    void F32(float value) { Raw(&value, sizeof(value)); }
    void Raw(const void* data, size_t size) {
        const auto* bytes = static_cast<const uint8_t*>(data);
        out.insert(out.end(), bytes, bytes + size);
    }
    void Pad() {
        while (out.size() % 4 != 0) {
            out.push_back(0);
        }
    }
    // Starts a section and returns the offset of its size field.
    size_t Begin(const char* id) {
        Raw(id, 4);
        U32(0);
        return out.size() - 4;
    }
    // Sets the size to the bytes written since Begin, before any padding.
    void End(size_t sizeField) {
        const uint32_t size = static_cast<uint32_t>(out.size() - sizeField - 4);
        std::memcpy(out.data() + sizeField, &size, sizeof(size));
    }
    std::vector<uint8_t> out;
};

void WriteSequence(const Sequence& sequence, Writer& writer) {
    const size_t cpan = writer.Begin("CPAN");
    const size_t object = writer.Begin("ANIM");
    char name[kObjectNameSize] = {};
    std::memcpy(name, sequence.name.data(), sequence.name.size());
    writer.Raw(name, kObjectNameSize);
    const auto count = static_cast<uint32_t>(sequence.keys.size());
    writer.U32(count);
    writer.U32(0);
    writer.U32(count > 0 ? count - 1 : 0);
    writer.U32(static_cast<uint32_t>(sequence.boneTag));
    writer.End(object);
    const size_t frames = writer.Begin(sequence.translation ? "KRT0" : "KR00");
    for (const Key& key : sequence.keys) {
        // ANPK stores the conjugate; the game conjugates on load.
        writer.F32(-key.rotation[0]);
        writer.F32(-key.rotation[1]);
        writer.F32(-key.rotation[2]);
        writer.F32(key.rotation[3]);
        for (int i = 0; sequence.translation && i < 3; ++i) {
            writer.F32(key.translation[i]);
        }
        writer.F32(key.time);
    }
    writer.End(frames);
    writer.End(cpan);
}

void WriteClip(const Clip& clip, Writer& writer) {
    const size_t name = writer.Begin("NAME");
    writer.Raw(clip.name.c_str(), clip.name.size() + 1);
    writer.End(name);
    writer.Pad();
    const size_t data = writer.Begin("DGAN");
    const size_t info = writer.Begin("INFO");
    writer.U32(static_cast<uint32_t>(clip.sequences.size()));
    writer.U32(0);
    writer.End(info);
    for (const Sequence& sequence : clip.sequences) {
        WriteSequence(sequence, writer);
    }
    writer.End(data);
}

}  // namespace

bool WriteAnpk(const Library& library, std::vector<uint8_t>& out, std::string& error) {
    for (const Clip& clip : library.clips) {
        if (clip.name.size() > kMaxClipName) {
            error = "clip name " + clip.name + " is longer than 23 characters";
            return false;
        }
        for (const Sequence& sequence : clip.sequences) {
            if (sequence.name.size() >= kObjectNameSize) {
                error = clip.name + ": node name " + sequence.name +
                        " is longer than 27 characters";
                return false;
            }
        }
    }
    Writer writer;
    const size_t package = writer.Begin("ANPK");
    const size_t info = writer.Begin("INFO");
    writer.U32(static_cast<uint32_t>(library.clips.size()));
    writer.Raw(library.name.c_str(), library.name.size() + 1);
    writer.End(info);
    writer.Pad();
    for (const Clip& clip : library.clips) {
        WriteClip(clip, writer);
    }
    writer.End(package);
    out = std::move(writer.out);
    return true;
}

bool WritePackage(const Library& library, bool anpk, std::vector<uint8_t>& out,
                  std::string& error) {
    return anpk || library.floatKeys ? WriteAnpk(library, out, error)
                                         : WriteAnp3(library, out, error);
}

}  // namespace anim
