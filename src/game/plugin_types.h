#pragma once

#include <cstdint>

// Constants of the RenderWare 3.6 MatFX, skin and HAnim plugins the loader
// passes.
namespace game {

// RpMatFXMaterialFlags: rpMATFXEFFECTBUMPMAP, ENVMAP, BUMPENVMAP, DUAL,
// UVTRANSFORM and DUALUVTRANSFORM.
constexpr int32_t kMatFxBumpMap = 1;
constexpr int32_t kMatFxEnvMap = 2;
constexpr int32_t kMatFxBumpEnvMap = 3;
constexpr int32_t kMatFxDual = 4;
constexpr int32_t kMatFxUvTransform = 5;
constexpr int32_t kMatFxDualUvTransform = 6;

// RpSkinType rpSKINTYPEGENERIC and rpSKINTYPEMATFX.
constexpr int32_t kSkinTypeGeneric = 1;
constexpr int32_t kSkinTypeMatFx = 2;

// rpHANIMSTDKEYFRAMESIZE. The HAnim frame reader (0x7C4A00) passes the stored
// key frame size to RtAnimInterpolatorCreate (0x7CD520), which allocates
// numNodes frames of that size and steps through them by it; the HAnim
// plugin registers a single key frame scheme, of 36-byte frames (0x7C46B5),
// and the game's skinned animation writes its own frames into that block
// (RpAnimBlendClumpInitSkinned, 0x4D6510).
constexpr int32_t kHAnimKeyFrameSize = 36;

// The rpHANIMHIERARCHY* flags of a hierarchy that owns its arrays:
// UPDATEMODELLINGMATRICES, UPDATELTMS and LOCALSPACEMATRICES. NOMATRICES
// (0x2) makes the frame reader leave the matrix array null (test al,2 at
// 0x7C4B18), and once CClumpModelInfo::SetClump has set the flags to 0x3000
// (0x4C50FA) RpHAnimHierarchyUpdateMatrices (0x7C51D0) writes the bone
// matrices through it; SUBHIERARCHY (0x1) makes RpHAnimHierarchyDestroy
// (0x7C4D30) free neither array. RW defines no other bit.
constexpr uint32_t kHAnimHierarchyFlags = 0x7000;

}  // namespace game
