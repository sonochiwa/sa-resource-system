#pragma once

#include <cstdint>

// Constants of the RenderWare 3.6 MatFX and skin plugins the loader passes.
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

}  // namespace game
