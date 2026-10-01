#pragma once

#include "converter/convert/clump_atomics.h"
#include "converter/convert/cutscene_scene.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/texture_library.h"
#include "converter/gltf/glb_reader.h"
#include "converter/verify/ped_state.h"

#include <filesystem>
#include <string>
#include <vector>

// A clump loaded by name (cutscene models, special models without the stock
// ped skeleton) as the loader builds it, described the same way for the
// vanilla DFF and for a glb read back: every frame with its vanilla name
// (the clump root unnamed), the atomics' geometries, the texture dictionary,
// the HAnim nodes in order with their frames, and the skin's inverse bind
// matrices.
namespace verify {

struct ClumpState {
    // Frames, geometries and textures; boneIds and inverseBinds in HAnim node
    // order (inverseBinds empty without a skin).
    PedState skinned;
    // The frame name of each HAnim node.
    std::vector<std::string> nodeFrames;
};

// modelTextures holds the own TXD's textures (the first ownCount) and its
// parents'; vehicle.txd names stay on the materials, as shared textures. A
// further atomic of a frame that is no joint is on a child frame, as the
// converter writes it (PlaceClumpAtomics).
void BuildClumpReference(const convert::SourceModel& model,
                         const convert::ClumpSkeleton& skeleton,
                         const convert::TextureDictionary& modelTextures, size_t ownCount,
                         const convert::TextureDictionary& vehicleTextures,
                         const std::string& modelName, ClumpState& state,
                         std::vector<std::string>& explanations);

// Reads a clump glb the way the loader does (format.md 5.3): the root by
// role; frames are the root, the skin's joints and every node below the root
// except data nodes, skinned meshes and mesh-only leaves below a joint; a
// mesh node that is no frame is an atomic of its nearest frame ancestor; the
// HAnim nodes are the joints of the skinned mesh's skin, else of the first
// skin.
bool BuildClumpGlbState(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                        ClumpState& state, std::vector<std::string>& problems,
                        std::string& error);

}
