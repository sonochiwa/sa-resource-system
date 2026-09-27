#include "render/scene_lighting.h"

#include "game/render_api.h"

#include <algorithm>
#include <cmath>

namespace render {
namespace {

// D3DRS_FOGENABLE and D3DRS_FOGCOLOR.
constexpr uint32_t kStateFogEnable = 28;
constexpr uint32_t kStateFogColour = 34;
constexpr float kGamma = 2.2f;
// The sky light that gives the environment map its full brightness: the
// timecycle's ambient plus a share of its sunlight, both linear.
constexpr float kSkyAmbientWeight = 2.0f;
constexpr float kSkySunWeight = 0.5f;
constexpr float kMinSky = 0.03f;

float ToLinear(float value) {
    return std::pow(std::max(value, 0.0f), kGamma);
}

void SetLinear(float (&out)[4], const game::RwRGBAReal& colour, float scale = 1.0f) {
    out[0] = ToLinear(colour.red) * scale;
    out[1] = ToLinear(colour.green) * scale;
    out[2] = ToLinear(colour.blue) * scale;
    out[3] = 1.0f;
}

float Luminance(const float (&colour)[4]) {
    return colour[0] * 0.2126f + colour[1] * 0.7152f + colour[2] * 0.0722f;
}

game::RwFrame* FrameOf(const void* object) {
    return static_cast<game::RwFrame*>(static_cast<const game::RwObject*>(object)->parent);
}

// The direction a light shines towards, reversed: towards the light.
void SetTowardsLight(float (&out)[4], game::RpLight* light) {
    out[0] = 0.0f;
    out[1] = 0.0f;
    out[2] = 1.0f;
    out[3] = 0.0f;
    game::RwFrame* frame = light ? FrameOf(light) : nullptr;
    const game::RwMatrix* ltm = frame ? game::FrameLtm(frame) : nullptr;
    if (ltm) {
        out[0] = -ltm->at.x;
        out[1] = -ltm->at.y;
        out[2] = -ltm->at.z;
    }
}

bool LightsAtomics(const game::RpLight* light) {
    return light && (light->object.flags & game::kLightLightsAtomics) != 0;
}

void GatherCamera(SceneConstants& scene) {
    game::RwCamera* camera = game::CurrentCamera();
    game::RwFrame* frame = camera ? FrameOf(camera) : nullptr;
    const game::RwMatrix* ltm = frame ? game::FrameLtm(frame) : nullptr;
    if (!ltm) {
        return;
    }
    scene.eye[0] = ltm->pos.x;
    scene.eye[1] = ltm->pos.y;
    scene.eye[2] = ltm->pos.z;
    scene.cameraForward[0] = ltm->at.x;
    scene.cameraForward[1] = ltm->at.y;
    scene.cameraForward[2] = ltm->at.z;
    scene.fogRange[0] = camera->fogPlane;
    scene.fogRange[1] = camera->farPlane;
    const uint32_t fog = game::GetRenderState(kStateFogColour);
    scene.fogColour[0] = static_cast<float>((fog >> 16) & 0xFF) / 255.0f;
    scene.fogColour[1] = static_cast<float>((fog >> 8) & 0xFF) / 255.0f;
    scene.fogColour[2] = static_cast<float>(fog & 0xFF) / 255.0f;
    scene.fogColour[3] = game::GetRenderState(kStateFogEnable) != 0 ? 1.0f : 0.0f;
}

void GatherExtraLights(SceneConstants& scene) {
    const int32_t count = std::min<int32_t>(game::ExtraDirectionalCount(),
                                            static_cast<int32_t>(6));
    for (int32_t i = 0; i < count; ++i) {
        game::RpLight* light = game::ExtraDirectional(i);
        if (!LightsAtomics(light) || light->object.subType != game::kLightDirectional) {
            continue;
        }
        SetLinear(scene.lightColours[i], light->color);
        SetTowardsLight(scene.lightDirections[i], light);
    }
}

}  // namespace

SceneConstants GatherScene(bool dynamic, bool lit, bool prelit, bool vehicle) {
    SceneConstants scene = {};
    scene.shading[1] = dynamic && lit ? 1.0f : 0.0f;
    scene.shading[2] = prelit ? 1.0f : 0.0f;
    game::RpLight* direct = game::DirectLight();
    if (dynamic && lit) {
        game::RpLight* ambient = game::AmbientLight();
        if (ambient) {
            SetLinear(scene.ambient, ambient->color);
        }
        if (LightsAtomics(direct)) {
            SetLinear(scene.sunColour, direct->color);
        }
        GatherExtraLights(scene);
    } else if (!dynamic) {
        SetLinear(scene.ambient, game::FrameAmbientColour());
        scene.ambient[3] = lit ? 1.0f : 0.0f;
        SetLinear(scene.sunColour, game::FrameDirectionalColour());
    }
    SetTowardsLight(scene.sunDirection, direct);

    float frameAmbient[4] = {};
    float frameSun[4] = {};
    SetLinear(frameAmbient, game::FrameAmbientColour());
    SetLinear(frameSun, game::FrameDirectionalColour());
    const float sky = std::clamp(Luminance(frameAmbient) * kSkyAmbientWeight +
                                     Luminance(frameSun) * kSkySunWeight,
                                 kMinSky, 1.0f);
    scene.shading[3] = sky * (vehicle ? game::EnvMapLightMultiplier() : 1.0f);
    GatherCamera(scene);
    return scene;
}

}  // namespace render
