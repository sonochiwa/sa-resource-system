#pragma once

#include <cstdint>

// The pixel shader constants that describe the scene around one atomic:
// lights, camera and fog (registers c4 to c23 of pbr.ps.hlsl).
namespace render {

struct SceneConstants {
    // x is filled per mesh (emissive UV set); y lit, z prelit, w environment
    // intensity.
    float shading[4];
    float ambient[4];
    float sunColour[4];
    float sunDirection[4];
    float eye[4];
    float cameraForward[4];
    float fogColour[4];
    float fogRange[4];
    float lightColours[6][4];
    float lightDirections[6][4];
};
constexpr uint32_t kSceneFirstRegister = 4;
constexpr uint32_t kSceneRegisters = sizeof(SceneConstants) / (4 * sizeof(float));

// Vehicles and peds (dynamic) take the world lights as the game set them
// for the entity being drawn (CRenderer::SetupLightingForEntity scales them)
// when their geometry is lit; buildings take this frame's timecycle colours.
// The environment intensity follows the sky light, and for vehicles the
// game's own environment map multiplier.
SceneConstants GatherScene(bool dynamic, bool lit, bool prelit, bool vehicle);

}  // namespace render
