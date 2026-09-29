#pragma once

#include "converter/formats/byte_reader.h"

#include <cstdint>
#include <string>
#include <vector>

// IFP animation packages: ANP3, used by the game's own animations, and ANPK,
// used by the cutscene animations. Values are kept as stored: frame times
// are absolute (the game turns them into deltas on load), and the game
// conjugates ANPK rotations on load.
namespace formats {

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

struct IfpKeyFrame {
    Quat rotation;
    Vec3 translation;
    Vec3 scale{1.0f, 1.0f, 1.0f};
    float time = 0.0f;
};

// One animated bone.
struct IfpSequence {
    std::string name;
    // -1 when the sequence is matched to a bone by name.
    int32_t boneTag = -1;
    bool hasTranslation = false;
    bool hasScale = false;
    // ANP3 frame types 3 and 4: 16-bit rotation (1/4096), time (1/60) and
    // translation (1/1024).
    bool compressed = false;
    // ANP3 frame type 1-4, or 0 for ANPK.
    uint32_t frameType = 0;
    std::vector<IfpKeyFrame> frames;
};

struct IfpClip {
    std::string name;
    // ANP3 only: flags and the frame data size the game allocates.
    uint32_t flags = 0;
    uint32_t frameDataSize = 0;
    std::vector<IfpSequence> sequences;
};

struct IfpFile {
    // "ANP3" or "ANPK".
    std::string format;
    std::string blockName;
    std::vector<IfpClip> clips;
};

// Zero bytes after the package are IMG padding.
ParseStatus ParseIfp(ByteSpan file, IfpFile& ifp);

// The rotation the engine uses: CAnimManager::LoadAnimFile conjugates the
// rotations of an ANPK package.
Quat EngineRotation(const Quat& stored, bool anpk);

// True when a later sequence of the clip binds the same frame: the same bone
// tag, or without tags the same name ignoring case (the engine binds by the
// upper-case hash). CAnimBlendAssociation::Init binds the sequences in
// order, so the later one takes the frame and this one never plays.
bool IsSuperseded(const IfpClip& clip, size_t index);

}
