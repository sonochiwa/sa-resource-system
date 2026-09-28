#pragma once

#include "model/mesh_data.h"
#include "model/transform.h"
#include "ped/ped_bones.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Plugin data of skinned models in the layout the DFF streams it, for the
// plugins' own stream readers.
namespace ped {

// rpHANIMPOPPARENTMATRIX and rpHANIMPUSHPARENTMATRIX.
constexpr uint32_t kHAnimPop = 1;
constexpr uint32_t kHAnimPush = 2;

struct HAnimNode {
    int32_t boneId;
    uint32_t flags;
};

// HAnim PLG of a frame: its bone ID, and on the frame that carries the
// hierarchy the node table (hierarchy flags 0, standard key frame size).
std::vector<uint8_t> HAnimStream(int32_t boneId, const std::vector<HAnimNode>& nodes);

// Skin PLG of a geometry: the bones in hierarchy order, the used bones and the
// most influences per vertex as the vanilla files store them (every bone and
// count with a non-zero weight), the vertices' bone indices through
// boneOfJoint and weights, and the inverse bind matrices; no split data.
bool SkinStream(const model::MeshData& mesh, const std::vector<uint8_t>& boneOfJoint,
                const std::array<model::Mat4, kStockBoneCount>& inverseBinds,
                std::vector<uint8_t>& stream, std::string& error);

// The same for any bone count: one bone per inverse bind matrix (at most 255).
bool SkinStream(const model::MeshData& mesh, const std::vector<uint8_t>& boneOfJoint,
                const std::vector<model::Mat4>& inverseBinds, std::vector<uint8_t>& stream,
                std::string& error);

}  // namespace ped
