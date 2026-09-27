#include "converter/verify/anim_rebuild.h"

#include "anim/anp3_writer.h"
#include "anim/anpk_writer.h"
#include "anim/library.h"
#include "converter/ascii_text.h"
#include "converter/convert/anim_keys.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

namespace verify {

namespace {

constexpr size_t kExamples = 3;
// Largest length error of a unit rotation stored in 1/4096 steps.
constexpr double kLengthReach = 1e-3;
constexpr float kRotationScale = 4096.0f;
constexpr float kTranslationScale = 1024.0f;
constexpr float kTimeScale = 60.0f;
// Float keys the converter normalised or shifted stay within this of the IFP.
constexpr float kFloatTolerance = 1e-5f;

struct Differences {
    size_t keys = 0;
    size_t count = 0;
    std::map<std::string, std::pair<size_t, std::vector<std::string>>> kinds;

    void Add(const std::string& kind, const std::string& text) {
        auto& entry = kinds[kind];
        if (entry.second.size() < kExamples) {
            entry.second.push_back(text);
        }
        ++entry.first;
        count += kind.rfind("explained", 0) == 0 ? 0 : 1;
    }
};

bool SameBinding(const formats::IfpSequence& a, const formats::IfpSequence& b) {
    if (a.boneTag != -1 || b.boneTag != -1) {
        return a.boneTag == b.boneTag;
    }
    return ToLowerAscii(a.name) == ToLowerAscii(b.name);
}

// A later sequence binds the same bone; the converter keeps only that one.
bool IsSuperseded(const formats::IfpClip& clip, size_t index) {
    for (size_t i = index + 1; i < clip.sequences.size(); ++i) {
        if (SameBinding(clip.sequences[index], clip.sequences[i])) {
            return true;
        }
    }
    return false;
}

bool HasPlayableKey(const formats::IfpSequence& sequence) {
    for (const formats::IfpKeyFrame& frame : sequence.frames) {
        if (convert::IsPlayableKey(frame, sequence)) {
            return true;
        }
    }
    return false;
}

bool Equal(float a, float b) {
    return std::memcmp(&a, &b, sizeof(float)) == 0;
}

// Both normalise to the same float rotation: the glb cannot tell them apart,
// as with (0, 0, 0, 4095) and (0, 0, 0, 4096) in 1/4096 steps.
bool SameDirection(const formats::Quat& a, const formats::Quat& b) {
    const double qa[4] = {a.x, a.y, a.z, a.w};
    const double qb[4] = {b.x, b.y, b.z, b.w};
    double la = 0.0;
    double lb = 0.0;
    for (int i = 0; i < 4; ++i) {
        la += qa[i] * qa[i];
        lb += qb[i] * qb[i];
    }
    la = std::sqrt(la);
    lb = std::sqrt(lb);
    for (int i = 0; i < 4; ++i) {
        if (static_cast<float>(qa[i] / la) != static_cast<float>(qb[i] / lb)) {
            return false;
        }
    }
    return true;
}

// A 16-bit value read back the way formats::ParseIfp reads it.
float Unpacked(int32_t value, float scale) {
    return static_cast<float>(static_cast<int16_t>(value)) * (1.0f / scale);
}

float Truncated(float value, float scale) {
    return Unpacked(static_cast<int32_t>(value * scale), scale);
}

// A key as the game holds it after loading: an ANPK key the game compresses
// is conjugated and cut to 16 bits the way its loader does.
// The 16-bit key the game's ANPK loader makes of a float key it compresses.
formats::IfpKeyFrame Compressed(const formats::IfpKeyFrame& frame) {
    formats::IfpKeyFrame result = frame;
    result.rotation = {Truncated(frame.rotation.x, kRotationScale),
                       Truncated(frame.rotation.y, kRotationScale),
                       Truncated(frame.rotation.z, kRotationScale),
                       Truncated(frame.rotation.w, kRotationScale)};
    result.translation = {Truncated(frame.translation.x, kTranslationScale),
                          Truncated(frame.translation.y, kTranslationScale),
                          Truncated(frame.translation.z, kTranslationScale)};
    result.time = Unpacked(static_cast<int32_t>(frame.time * kTimeScale + 0.5f), kTimeScale);
    return result;
}

formats::IfpKeyFrame EngineFrame(const formats::IfpKeyFrame& frame, bool anpk, bool compressed) {
    formats::IfpKeyFrame result = frame;
    result.rotation = convert::EngineRotation(frame.rotation, anpk);
    return anpk && compressed ? Compressed(result) : result;
}

bool Near(const formats::Quat& a, const formats::Quat& b, float tolerance) {
    return std::fabs(a.x - b.x) <= tolerance && std::fabs(a.y - b.y) <= tolerance &&
           std::fabs(a.z - b.z) <= tolerance && std::fabs(a.w - b.w) <= tolerance;
}


std::string Pair(const formats::Quat& q, const formats::IfpKeyFrame& b) {
    char text[160];
    std::snprintf(text, sizeof(text), " (%.9g %.9g %.9g %.9g) != (%.9g %.9g %.9g %.9g)", q.x, q.y,
                  q.z, q.w, b.rotation.x, b.rotation.y, b.rotation.z, b.rotation.w);
    return text;
}

formats::Quat Negated(const formats::Quat& q) {
    return {-q.x, -q.y, -q.z, -q.w};
}

// Why a rebuilt rotation differs from the one the game holds, or nullptr
// when they are equal.
const char* RotationDifference(const formats::Quat& q, const formats::Quat& b,
                               const formats::Quat& stored, bool anpk, bool compressed) {
    // Zeros of either sign are the same component; a 16-bit zero reads as +0.
    const auto same = [](float x, float y) { return Equal(x, y) || (x == 0.0f && y == 0.0f); };
    const auto matches = [&](float sign) {
        return same(sign * q.x, b.x) && same(sign * q.y, b.y) && same(sign * q.z, b.z) &&
               same(sign * q.w, b.w);
    };
    if (matches(1.0f)) {
        return nullptr;
    }
    if (matches(-1.0f)) {
        // The converter keeps each rotation in the hemisphere of the one
        // before; the game does the same when it uncompresses a clip.
        return anpk ? "explained: ANPK rotation in the other hemisphere" : "rotation negated";
    }
    const double length = std::sqrt(
        static_cast<double>(stored.x) * stored.x + static_cast<double>(stored.y) * stored.y +
        static_cast<double>(stored.z) * stored.z + static_cast<double>(stored.w) * stored.w);
    // Normalising moves a component by up to its length error; the game then
    // cuts it to 16 bits, one more step.
    const float reach =
        static_cast<float>((1.0 + kRotationScale * std::fabs(length - 1.0)) / kRotationScale) +
        1e-6f;
    const formats::Quat opposite = {-b.x, -b.y, -b.z, -b.w};
    if (anpk && (Near(q, b, reach) || Near(q, opposite, reach))) {
        return "explained: ANPK rotation normalised by the converter";
    }
    if (!anpk && !compressed && Near(q, b, kFloatTolerance)) {
        return "explained: float rotation normalised by the converter";
    }
    // The converter writes unit rotations; a stored length beyond the reach
    // of the 1/4096 grid cannot come back.
    if (std::fabs(length - 1.0) > kLengthReach) {
        return "explained: normalised rotation";
    }
    return SameDirection(q, b) ? "explained: grid point of the same direction" : "rotation";
}

// The keys the converter carried: every key, or only the playable ones when
// that is what the rebuild holds.
std::vector<const formats::IfpKeyFrame*> CarriedKeys(const formats::IfpSequence& vanilla,
                                                     size_t rebuiltCount, Differences& out,
                                                     const std::string& label) {
    std::vector<const formats::IfpKeyFrame*> keys;
    for (const formats::IfpKeyFrame& frame : vanilla.frames) {
        keys.push_back(&frame);
    }
    if (keys.size() == rebuiltCount) {
        return keys;
    }
    keys.clear();
    for (const formats::IfpKeyFrame& frame : vanilla.frames) {
        if (convert::IsPlayableKey(frame, vanilla)) {
            keys.push_back(&frame);
        }
    }
    if (keys.size() == rebuiltCount) {
        out.Add("explained: unplayable keys dropped", label);
        return keys;
    }
    out.Add("key count", label + ": " + std::to_string(rebuiltCount) + " keys, " +
                             std::to_string(vanilla.frames.size()) + " in the IFP");
    return {};
}

void CompareKeys(const std::string& label, const formats::IfpSequence& vanilla,
                 const formats::IfpSequence& rebuilt, bool anpk, Differences& out) {
    const std::vector<const formats::IfpKeyFrame*> keys =
        CarriedKeys(vanilla, rebuilt.frames.size(), out, label);
    float previous = 0.0f;
    // q and -q are one rotation and the engine aligns signs when it blends
    // animations, so an editor that negates a whole sequence changes nothing;
    // the first key decides.
    float sign = 1.0f;
    for (size_t i = 0; i < keys.size(); ++i) {
        bool repeated = false;
        previous = convert::PlaybackTime(keys[i]->time, keys[0]->time, i == 0, previous, repeated);
        const formats::IfpKeyFrame a = EngineFrame(*keys[i], anpk, rebuilt.compressed);
        const formats::IfpKeyFrame& b = rebuilt.frames[i];
        const std::string where = label + " key " + std::to_string(i);
        ++out.keys;
        if (i == 0 && RotationDifference(a.rotation, b.rotation, keys[i]->rotation, anpk,
                                          rebuilt.compressed) != nullptr &&
            RotationDifference(Negated(a.rotation), b.rotation, keys[i]->rotation, anpk,
                               rebuilt.compressed) == nullptr) {
            sign = -1.0f;
            out.Add("explained: sequence negated as a whole", label);
        }
        const formats::Quat q = sign < 0.0f ? Negated(a.rotation) : a.rotation;
        if (const char* kind = RotationDifference(q, b.rotation, keys[i]->rotation, anpk,
                                                  rebuilt.compressed)) {
            out.Add(kind, where + Pair(q, b));
        }
        const bool restored = !rebuilt.compressed && keys[0]->time != 0.0f &&
                              std::fabs(a.time - b.time) <= kFloatTolerance;
        if (!Equal(a.time, b.time)) {
            out.Add(repeated   ? "explained: repeated or backward time raised by the converter"
                    : restored ? "explained: float time shifted and restored"
                               : "time",
                    where + ": " + std::to_string(b.time) + " != " + std::to_string(a.time));
        }
        if (vanilla.hasTranslation &&
            (!Equal(a.translation.x, b.translation.x) || !Equal(a.translation.y, b.translation.y) ||
             !Equal(a.translation.z, b.translation.z))) {
            out.Add("translation", where);
        }
    }
}

void CompareClip(const formats::IfpClip& vanilla, const formats::IfpClip& rebuilt, bool anpk,
                 Differences& out) {
    if (!anpk && vanilla.flags != rebuilt.flags) {
        out.Add("clip flags", vanilla.name + ": " + std::to_string(rebuilt.flags) + " != " +
                                  std::to_string(vanilla.flags));
    }
    size_t next = 0;
    for (size_t s = 0; s < vanilla.sequences.size(); ++s) {
        const formats::IfpSequence& sequence = vanilla.sequences[s];
        const std::string label = vanilla.name + "/" + sequence.name;
        if (IsSuperseded(vanilla, s)) {
            out.Add("explained: superseded sequence", label);
            continue;
        }
        if (next >= rebuilt.sequences.size() ||
            !SameBinding(sequence, rebuilt.sequences[next])) {
            out.Add(HasPlayableKey(sequence) ? "sequence missing"
                                             : "explained: sequence without playable keys",
                    label);
            continue;
        }
        const formats::IfpSequence& match = rebuilt.sequences[next++];
        if (match.name != sequence.name) {
            // A bone tag overwrites the low half of the name hash, and the
            // engine never reads the rest, so a tagged sequence keeps the name
            // of the glb node.
            const char* kind = "sequence name";
            if (sequence.boneTag != -1) {
                kind = "explained: tagged sequence name";
            } else if (ToLowerAscii(match.name) == ToLowerAscii(sequence.name)) {
                // The game binds by the upper-case hash of the name.
                kind = "explained: sequence name case";
            }
            out.Add(kind, label + " is " + match.name);
        }
        if (!anpk && match.frameType != sequence.frameType) {
            out.Add("frame type", label + ": " + std::to_string(match.frameType) + " != " +
                                      std::to_string(sequence.frameType));
        }
        CompareKeys(label, sequence, match, anpk, out);
    }
    if (next != rebuilt.sequences.size()) {
        out.Add("sequence added", vanilla.name);
    }
}

// The package the plugin hands the game: ANPK floats for a cutscene, whose
// compression the cutscene decides, else ANP3. An ANPK rebuild is read back
// with the rotations the game uses, so it compares with the IFP in floats.
bool Rebuild(anim::Library& library, bool cutscene, formats::IfpFile& rebuilt,
             std::string& error) {
    std::vector<uint8_t> bytes;
    const bool written = cutscene ? anim::WriteAnpk(library, bytes, error)
                                  : anim::WriteAnp3(library, bytes, error);
    if (!written) {
        return false;
    }
    const formats::ParseStatus status = formats::ParseIfp({bytes.data(), bytes.size()}, rebuilt);
    if (!status.Ok()) {
        error = "the written package does not parse: " + status.message;
        return false;
    }
    for (formats::IfpClip& clip : rebuilt.clips) {
        for (formats::IfpSequence& sequence : clip.sequences) {
            for (formats::IfpKeyFrame& frame : sequence.frames) {
                frame.rotation = convert::EngineRotation(frame.rotation, cutscene);
                if (cutscene) {
                    frame = Compressed(frame);
                }
            }
            sequence.compressed = sequence.compressed || cutscene;
        }
    }
    return true;
}

}  // namespace

bool CheckRebuild(const std::string& label, const std::string& blockName, bool cutscene,
                  const std::vector<uint8_t>& glb, const formats::IfpFile& ifp) {
    anim::Library library;
    formats::IfpFile rebuilt;
    std::string error;
    if (!anim::ReadLibrary(glb.data(), glb.size(), library, error)) {
        std::printf("%s: rebuild FAILED: %s\n", label.c_str(), error.c_str());
        return false;
    }
    library.name = cutscene ? ifp.blockName : blockName;
    if (!Rebuild(library, cutscene, rebuilt, error)) {
        std::printf("%s: rebuild FAILED: %s\n", label.c_str(), error.c_str());
        return false;
    }
    const bool anpk = ifp.format == "ANPK";
    Differences differences;
    std::map<std::string, const formats::IfpClip*> byName;
    for (const formats::IfpClip& clip : rebuilt.clips) {
        byName[ToLowerAscii(clip.name)] = &clip;
    }
    for (size_t i = 0; i < ifp.clips.size(); ++i) {
        const formats::IfpClip& clip = ifp.clips[i];
        const auto found = byName.find(ToLowerAscii(clip.name));
        if (found == byName.end()) {
            differences.Add("clip missing", clip.name);
            continue;
        }
        if (i >= rebuilt.clips.size() || &rebuilt.clips[i] != found->second) {
            differences.Add("clip order", clip.name);
        }
        CompareClip(clip, *found->second, anpk, differences);
    }
    std::printf("%s: rebuild %zu keys, %zu unexplained differences\n", label.c_str(),
                differences.keys, differences.count);
    for (const auto& [kind, entry] : differences.kinds) {
        std::printf("  rebuild %s: %zu", kind.c_str(), entry.first);
        for (const std::string& example : entry.second) {
            std::printf("; %s", example.c_str());
        }
        std::printf("\n");
    }
    return differences.count == 0;
}

}
