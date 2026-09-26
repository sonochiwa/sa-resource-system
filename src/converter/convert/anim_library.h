#pragma once

#include "converter/convert/anim_keys.h"
#include "converter/convert/anim_skeleton.h"
#include "converter/convert/anim_sources.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

// Output location of animation libraries below content/base.
constexpr const char* kAnimationsDir = "anims";

struct AnimationConversion {
    std::filesystem::path glb;
    std::filesystem::path manifest;
    size_t clips = 0;
    size_t channels = 0;
    KeyAdjustments adjustments;
    // Changes to the vanilla data and structure the format does not carry.
    std::vector<std::string> notes;
};

// <outDir>/content/base/anims/<name>
std::filesystem::path AnimationLibraryDirectory(const std::filesystem::path& outDir,
                                                const std::string& name);

// Converts one IFP into <outDir>/content/base/anims/<name>/{asset.json, <name>.glb}:
// the stock ped skeleton plus a node for every other bone the file animates,
// and one glTF animation per clip.
bool ConvertAnimationLibrary(AnimationFiles& files, const PedSkeleton& skeleton,
                             const AnimationSource& source, const std::filesystem::path& outDir,
                             AnimationConversion& result, std::string& error);

}
