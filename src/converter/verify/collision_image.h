#pragma once

#include "converter/formats/collision.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// What the engine keeps of a collision model once it is loaded: CColModel's
// bounds and flags and CCollisionData's arrays, in their order, for the
// vanilla entry and for the entry the loader compiles from the glb.
namespace verify {

// How the model reaches the engine.
enum class CollisionPath {
    // A COL archive entry: the loaders 0x537580 (COL1), 0x537EE0 (COL2),
    // 0x537CE0 (COL3) and 0x537AE0 (COL4) keep the data as stored.
    kArchive,
    // A vehicle clump's Collision Model chunk (0x41B1D0): the same loaders,
    // then CColModel::MakeMultipleAlloc (0x40F740), whose CCollisionData::Copy
    // (0x40F120) keeps no face groups and copies boxes with CColBox::operator=
    // (0x40EEC0), which leaves the fourth surface byte out.
    kClumpChunk,
};

struct CollisionImage {
    bool present = false;
    // Bounds and flags, then one line per sphere, box, face and shadow face;
    // "?" marks a byte the loader never writes.
    std::vector<std::string> lines;
    // Face group ranges, first and last face.
    std::vector<std::array<uint16_t, 2>> groups;
    // Every group box holds the corners of its faces.
    bool groupsHold = true;
};

CollisionImage DescribeCollision(const formats::ColModel& model, CollisionPath path);

// Lines must be equal in order, but for a byte the game never writes ("?");
// face groups follow the documented rule (format.md 11), so their ranges are
// counted, not required.
void CompareCollisionImages(const CollisionImage& vanilla, const CollisionImage& compiled,
                            std::vector<std::string>& differences,
                            std::vector<std::string>& explained,
                            std::vector<std::string>& summary);

}  // namespace verify
