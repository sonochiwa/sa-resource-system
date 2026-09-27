#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/ped_scene.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/transform.h"
#include "converter/gltf/glb_reader.h"
#include "converter/verify/model_state.h"
#include "ped/skin_stream.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// A ped as the loader builds it, described the same way for the vanilla DFF
// and for a glb read back: the clump root and joint frames (the loader's
// joint names, format.md 6.1), the HAnim nodes in the order the engine walks
// them, the skinned geometry with its bone indices in stock order, the whole
// texture dictionary, and the skin's inverse bind matrices.
namespace verify {

struct PedState {
    // The clump root is the frame with the empty name.
    ModelState model;
    // HAnim nodes with their push and pop flags, in hierarchy order.
    std::vector<ped::HAnimNode> hierarchy;
    // Bone IDs in stock order and their inverse bind matrices (GTA axes).
    std::vector<int32_t> boneIds;
    std::vector<convert::Matrix4> inverseBinds;
};

// The vanilla ped. Explanations list what the loader writes differently:
// joint names other than the stock ones.
void BuildPedReference(const convert::SourceModel& model,
                       const convert::PedSkeletonFrames& skeleton,
                       const convert::TextureDictionary& modelTextures, PedState& state,
                       std::vector<std::string>& explanations);

// Reads a ped glb the way the loader does: the root by role, joints by
// boneId, frames relative to the root, the hierarchy the loader derives from
// the joint tree, the skinned mesh's atomic on its nearest frame ancestor (the
// clump root when it has none), the textures with rasters from the texture
// cache, and the loose PNG files beside the glb.
bool BuildPedGlbState(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                      const std::filesystem::path& textureCache, PedState& state,
                      std::vector<std::string>& problems, std::string& error);

}
