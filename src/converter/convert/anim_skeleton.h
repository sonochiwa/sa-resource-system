#pragma once

#include "converter/convert/game_files.h"
#include "converter/convert/transform.h"

#include <cstdint>
#include <string>
#include <vector>

namespace convert {

struct SkeletonBone {
    // The vanilla frame name, leading spaces included.
    std::string name;
    int32_t boneId = 0;
    // Index of the parent bone, or -1 for the first bone, whose parent is the clump root.
    int parent = -1;
    // Transform relative to the parent frame, GTA axes.
    Matrix4 local;
};

// The stock ped skeleton: the 32 bones of male01 in its HAnim order, which
// is the order the engine binds static ped animation groups to.
struct PedSkeleton {
    std::vector<SkeletonBone> bones;

    // Index of the bone with that ID, or -1.
    int Find(int32_t boneId) const;
};

// Reads the rest pose from male01.dff in models/gta3.img and checks the bone
// IDs and their order against the stock table.
bool LoadPedSkeleton(GameFiles& files, PedSkeleton& skeleton, std::string& error);

}
