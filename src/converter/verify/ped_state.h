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
    // HAnim nodes with their push and pop flags, in hierarchy order, and the
    // hierarchy's flags and key frame size.
    std::vector<ped::HAnimNode> hierarchy;
    ped::HAnimHeader header;
    // Bone IDs in stock order and their inverse bind matrices (GTA axes)
    // with the matrices' flag and pad words.
    std::vector<int32_t> boneIds;
    std::vector<convert::Matrix4> inverseBinds;
    std::vector<ped::MatrixWords> inverseBindWords;
};

// The flag and pad words and the hierarchy header a joint's extras.gtasa
// give the loader (format.md 6.3); the defaults for a node without them.
ped::MatrixWords JointWords(const cgltf_node* joint);
ped::HAnimHeader JointHeader(const cgltf_node* joint);

// The same from the DFF: the words of a stored RwMatrix and the header of
// the frame that carries the hierarchy.
ped::MatrixWords StoredWords(const std::array<uint32_t, 16>& matrix);
ped::HAnimHeader StoredHeader(const formats::HAnimFrame& hanim);

// The vanilla ped. Explanations list what the loader writes differently:
// joint names other than the stock ones.
void BuildPedReference(const convert::SourceModel& model,
                       const convert::PedSkeletonFrames& skeleton,
                       const convert::TextureDictionary& modelTextures, PedState& state,
                       std::vector<std::string>& explanations);

// Reads a ped glb the way the loader does: the root by role, joints by
// boneId, frames relative to the root, the hierarchy the loader derives from
// the joint tree, the skinned mesh's atomic on its nearest frame ancestor (the
// clump root when it has none), the textures with rasters as the loader
// builds them from the content, and the loose PNG files beside the glb.
bool BuildPedGlbState(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                      PedState& state, std::vector<std::string>& problems,
                      std::string& error);

}
