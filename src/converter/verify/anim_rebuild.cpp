#include "converter/verify/anim_rebuild.h"

#include "anim/anpk_writer.h"
#include "anim/library.h"
#include "converter/ascii_text.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <map>

namespace verify {

namespace {

constexpr size_t kExamples = 3;

// Differences by kind, with the first examples. A kind starting with
// "explained" is one the engine never reads; any other fails the check.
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

enum class Match { kIdentical, kUnread, kDiffering };

// The game runs the loader with the x87 unit at 24-bit precision, where
// Direct3D leaves it; the rebuild does the same, so a result that depends on
// the precision shows as a difference.
class GamePrecision {
public:
    GamePrecision() {
        _controlfp_s(&saved_, 0, 0);
        unsigned int unused = 0;
        _controlfp_s(&unused, _PC_24, _MCW_PC);
    }
    ~GamePrecision() {
        unsigned int unused = 0;
        _controlfp_s(&unused, saved_, _MCW_PC);
    }
    GamePrecision(const GamePrecision&) = delete;
    GamePrecision& operator=(const GamePrecision&) = delete;

private:
    unsigned int saved_ = 0;
};

bool SameBits(float a, float b) {
    return std::memcmp(&a, &b, sizeof(float)) == 0;
}

bool SameBinding(const formats::IfpSequence& a, const formats::IfpSequence& b) {
    if (a.boneTag != -1 || b.boneTag != -1) {
        return a.boneTag == b.boneTag;
    }
    return ToLowerAscii(a.name) == ToLowerAscii(b.name);
}

std::string Floats(const float* a, const float* b, size_t count) {
    std::string text = " (";
    char number[24];
    for (size_t i = 0; i < count; ++i) {
        std::snprintf(number, sizeof(number), "%s%.9g", i > 0 ? " " : "", a[i]);
        text += number;
    }
    text += ") != (";
    for (size_t i = 0; i < count; ++i) {
        std::snprintf(number, sizeof(number), "%s%.9g", i > 0 ? " " : "", b[i]);
        text += number;
    }
    return text + ")";
}

bool SameFloats(const float* a, const float* b, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (!SameBits(a[i], b[i])) {
            return false;
        }
    }
    return true;
}

void CompareKeys(const std::string& label, const formats::IfpSequence& vanilla,
                 const formats::IfpSequence& rebuilt, Differences& out, Match& match) {
    for (size_t i = 0; i < vanilla.frames.size(); ++i) {
        const formats::IfpKeyFrame& a = vanilla.frames[i];
        const formats::IfpKeyFrame& b = rebuilt.frames[i];
        const std::string where = label + " key " + std::to_string(i);
        ++out.keys;
        const float qa[4] = {a.rotation.x, a.rotation.y, a.rotation.z, a.rotation.w};
        const float qb[4] = {b.rotation.x, b.rotation.y, b.rotation.z, b.rotation.w};
        if (!SameFloats(qa, qb, 4)) {
            out.Add("rotation", where + Floats(qb, qa, 4));
            match = Match::kDiffering;
        }
        if (!SameBits(a.time, b.time)) {
            out.Add("time", where + Floats(&b.time, &a.time, 1));
            match = Match::kDiffering;
        }
        const float ta[3] = {a.translation.x, a.translation.y, a.translation.z};
        const float tb[3] = {b.translation.x, b.translation.y, b.translation.z};
        if (vanilla.hasTranslation && !SameFloats(ta, tb, 3)) {
            out.Add("translation", where + Floats(tb, ta, 3));
            match = Match::kDiffering;
        }
    }
}

// Names and scale the engine does not read are reported as explained:
// CAnimBlendSequence::SetBoneTag replaces the name's hash with the tag and
// CAnimBlendAssociation::Init binds a tagged sequence by tag, SetName keeps
// only CKeyGen::GetUppercaseKey of a name, and CAnimManager::LoadAnimFile
// skips the scale of ANPK KRTS keys.
Match CompareSequence(const std::string& label, const formats::IfpSequence& vanilla,
                      const formats::IfpSequence& rebuilt, bool anpk, Differences& out) {
    Match match = Match::kIdentical;
    const auto unread = [&](const std::string& kind, const std::string& text) {
        out.Add(kind, text);
        match = match == Match::kIdentical ? Match::kUnread : match;
    };
    const auto differ = [&](const std::string& kind, const std::string& text) {
        out.Add(kind, text);
        match = Match::kDiffering;
    };
    if (rebuilt.name != vanilla.name) {
        if (vanilla.boneTag != -1) {
            unread("explained: name of a sequence bound by tag", label + " is " + rebuilt.name);
        } else if (ToLowerAscii(rebuilt.name) == ToLowerAscii(vanilla.name)) {
            unread("explained: case of a name", label + " is " + rebuilt.name);
        } else {
            differ("sequence name", label + " is " + rebuilt.name);
        }
    }
    if (vanilla.hasScale) {
        unread("explained: scale of KRTS keys", label);
    }
    if (rebuilt.boneTag != vanilla.boneTag || rebuilt.hasTranslation != vanilla.hasTranslation ||
        (!anpk && rebuilt.frameType != vanilla.frameType)) {
        differ("frame type or tag", label);
    }
    if (rebuilt.frames.size() != vanilla.frames.size()) {
        differ("key count", label + ": " + std::to_string(rebuilt.frames.size()) + " keys, " +
                                std::to_string(vanilla.frames.size()) + " in the IFP");
        return match;
    }
    CompareKeys(label, vanilla, rebuilt, out, match);
    return match;
}

// CAnimBlendHierarchy::CalcTotalTime: the latest time of a sequence's last key.
float ClipLength(const formats::IfpClip& clip) {
    float length = 0.0f;
    for (const formats::IfpSequence& sequence : clip.sequences) {
        if (!sequence.frames.empty()) {
            length = std::max(length, sequence.frames.back().time);
        }
    }
    return length;
}

size_t FrameBytes(const formats::IfpSequence& sequence) {
    constexpr size_t kSizes[] = {0, 20, 32, 10, 16};
    return sequence.frameType < 5 ? sequence.frames.size() * kSizes[sequence.frameType] : 0;
}

void Count(Match match, RebuildTally& tally) {
    tally.identical += match == Match::kIdentical ? 1 : 0;
    tally.unread += match == Match::kUnread ? 1 : 0;
    tally.differing += match == Match::kDiffering ? 1 : 0;
}

// A sequence a later one replaces is left out (formats::IsSuperseded); that
// is invisible to the engine only while the clip keeps its length.
void CompareClip(const formats::IfpClip& vanilla, const formats::IfpClip& rebuilt, bool anpk,
                 Differences& out, RebuildTally& tally) {
    const bool sameLength = SameBits(ClipLength(vanilla), ClipLength(rebuilt));
    size_t supersededBytes = 0;
    size_t next = 0;
    for (size_t s = 0; s < vanilla.sequences.size(); ++s) {
        const formats::IfpSequence& sequence = vanilla.sequences[s];
        const std::string label = vanilla.name + "/" + sequence.name;
        ++tally.sequences;
        if (formats::IsSuperseded(vanilla, s)) {
            supersededBytes += FrameBytes(sequence);
            out.Add(sameLength ? "explained: superseded sequence, the clip keeps its length"
                               : "superseded sequence that sets the clip length",
                    label);
            ++(sameLength ? tally.superseded : tally.differing);
            continue;
        }
        if (next >= rebuilt.sequences.size() ||
            !SameBinding(sequence, rebuilt.sequences[next])) {
            out.Add("sequence missing", label);
            ++tally.differing;
            continue;
        }
        Count(CompareSequence(label, sequence, rebuilt.sequences[next++], anpk, out), tally);
    }
    if (next != rebuilt.sequences.size()) {
        out.Add("sequence added", vanilla.name);
    }
    if (!anpk && (rebuilt.flags != vanilla.flags ||
                  rebuilt.frameDataSize + supersededBytes != vanilla.frameDataSize)) {
        out.Add("clip flags or frame size", vanilla.name);
    }
}

// The package the plugin hands the game: ANPK floats for a cutscene, whose
// compression the cutscene decides, else ANP3.
bool Rebuild(const std::vector<uint8_t>& glb, const std::string& name, bool cutscene,
             formats::IfpFile& rebuilt, std::string& error) {
    std::vector<uint8_t> bytes;
    {
        const GamePrecision precision;
        anim::Library library;
        if (!anim::ReadLibrary(glb.data(), glb.size(), library, error)) {
            return false;
        }
        library.name = name;
        if (!anim::WritePackage(library, cutscene, bytes, error)) {
            return false;
        }
    }
    const formats::ParseStatus status = formats::ParseIfp({bytes.data(), bytes.size()}, rebuilt);
    if (!status.Ok()) {
        error = "the written package does not parse: " + status.message;
        return false;
    }
    return true;
}

void Print(const std::string& label, const Differences& differences, const RebuildTally& tally) {
    std::printf("%s: rebuild %zu keys in %zu sequences: %zu identical, %zu differ only where the "
                "engine reads nothing, %zu superseded, %zu differ\n",
                label.c_str(), differences.keys, tally.sequences, tally.identical, tally.unread,
                tally.superseded, tally.differing);
    for (const auto& [kind, entry] : differences.kinds) {
        std::printf("  rebuild %s: %zu", kind.c_str(), entry.first);
        for (const std::string& example : entry.second) {
            std::printf("; %s", example.c_str());
        }
        std::printf("\n");
    }
}

}  // namespace

void RebuildTally::Add(const RebuildTally& other) {
    sequences += other.sequences;
    identical += other.identical;
    unread += other.unread;
    superseded += other.superseded;
    differing += other.differing;
}

bool CheckRebuild(const std::string& label, const std::string& blockName, bool cutscene,
                  const std::vector<uint8_t>& glb, const formats::IfpFile& ifp,
                  RebuildTally& tally) {
    formats::IfpFile rebuilt;
    std::string error;
    if (!Rebuild(glb, cutscene ? ifp.blockName : blockName, cutscene, rebuilt, error)) {
        std::printf("%s: rebuild FAILED: %s\n", label.c_str(), error.c_str());
        return false;
    }
    const bool anpk = ifp.format == "ANPK";
    Differences differences;
    RebuildTally library;
    if (rebuilt.format != ifp.format) {
        differences.Add("package format", rebuilt.format + " != " + ifp.format);
    }
    std::map<std::string, const formats::IfpClip*> byName;
    for (const formats::IfpClip& clip : rebuilt.clips) {
        byName[clip.name] = &clip;
    }
    for (size_t i = 0; i < ifp.clips.size(); ++i) {
        const formats::IfpClip& clip = ifp.clips[i];
        const auto found = byName.find(clip.name);
        if (found == byName.end()) {
            differences.Add("clip missing", clip.name);
            library.sequences += clip.sequences.size();
            library.differing += clip.sequences.size();
            continue;
        }
        if (i >= rebuilt.clips.size() || &rebuilt.clips[i] != found->second) {
            differences.Add("clip order", clip.name);
        }
        CompareClip(clip, *found->second, anpk, differences, library);
    }
    if (rebuilt.clips.size() != ifp.clips.size()) {
        differences.Add("clip count", std::to_string(rebuilt.clips.size()) + " != " +
                                          std::to_string(ifp.clips.size()));
    }
    Print(label, differences, library);
    tally.Add(library);
    return differences.count == 0;
}

}
