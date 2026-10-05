#pragma once

#include "game/plugin_types.h"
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

// The hierarchy flags and key frame size of a node table (format.md 6.3).
struct HAnimHeader {
    uint32_t flags = 0;
    int32_t keyFrameSize = game::kHAnimKeyFrameSize;
};

// The flag word and the three pad words of an RwMatrix as a DFF stores them
// (format.md 6.3); RwMatrixInvert reads the flag word.
using MatrixWords = std::array<uint32_t, 4>;

// False, with the reason, for a header the engine cannot use: a key frame
// size other than the HAnim plugin's 36 or a flag RW does not define for a
// hierarchy with its own matrices (game::kHAnimHierarchyFlags).
bool CheckHAnimHeader(const HAnimHeader& header, std::string& error);

// HAnim PLG of a frame: its bone ID, and on the frame that carries the
// hierarchy the header and the node table.
std::vector<uint8_t> HAnimStream(int32_t boneId, const std::vector<HAnimNode>& nodes,
                                 const HAnimHeader& header);

// Skin PLG of a geometry: the bones in hierarchy order, the used bones (the
// mesh's usedJoints through boneOfJoint, else every bone with a non-zero
// weight in ascending order) and the most influences per vertex with a
// non-zero weight, the vertices' bone indices through boneOfJoint and
// weights, and the inverse bind matrices with their words; no split data. A
// flag word may hold only the bits RW defines (rwMATRIXTYPEMASK and
// rwMATRIXINTERNALIDENTITY); usedJoints must name each joint at most once and
// every bone with a non-zero weight.
bool SkinStream(const model::MeshData& mesh, const std::vector<uint8_t>& boneOfJoint,
                const std::array<model::Mat4, kStockBoneCount>& inverseBinds,
                const std::array<MatrixWords, kStockBoneCount>& words,
                std::vector<uint8_t>& stream, std::string& error);

// The same for any bone count: one bone per inverse bind matrix (at most
// 255); `words` holds one entry per matrix, or none for zeros.
bool SkinStream(const model::MeshData& mesh, const std::vector<uint8_t>& boneOfJoint,
                const std::vector<model::Mat4>& inverseBinds,
                const std::vector<MatrixWords>& words, std::vector<uint8_t>& stream,
                std::string& error);

}  // namespace ped
