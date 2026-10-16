#include "autotest/profile_ground.h"

#include "core/log.h"
#include "game/audit_addresses.h"
#include "game/profile_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace autotest {
namespace {

struct Vector {
    float x, y, z;
};

using GroundFunction = float(__cdecl*)(Vector, bool*, void**);
using VerticalFunction = bool(__cdecl*)(const Vector&, float, game::ProfileColPoint*,
                                        void**, bool, bool, bool, bool, bool, bool, void*);
using LoadSceneFunction = void(__cdecl*)(const Vector&);
using WaterFunction = bool(__cdecl*)(Vector, float*, float*, float*);
ProfileGroundState g_state;

// Road vehicle nodes lie on the road. Between nodes the straight link
// leaves the road over crests, dips and bends by up to a few metres, while
// roads stacked over each other are at least a vehicle's clearance apart, so
// the road is the collision surface nearest the link height within this band.
constexpr float kRoadBand = 3.0f;
// Each further surface on a vertical line is looked for this far below the
// last one.
constexpr float kSurfaceGap = 0.05f;
constexpr uint32_t kMaxSurfaces = 8;

float Remember(float height) {
    g_state.nativeHeight = height;
    if (g_state.hasSource) {
        g_state.maxHintGap =
            std::max(g_state.maxHintGap, std::fabs(height - g_state.sourceHint));
    }
    return height;
}

template <typename T>
T Call(const core::PatternSite& site) {
    return reinterpret_cast<T>(site.address);
}

bool VerticalLine(float x, float y, float top, float bottom, float& height) {
    game::ProfileColPoint point = {};
    void* entity = nullptr;
    if (!Call<VerticalFunction>(game::kProfileVerticalLine)(
            {x, y, top}, bottom, &point, &entity, true, false, false, true, true, false,
            nullptr)) {
        return false;
    }
    height = point.position[2];
    return std::isfinite(height) && height < top && height >= bottom;
}

// Static scenes: the highest ground, objects included when the native ground
// query (which leaves them out) finds none.
bool Ground(float x, float y, float& height) {
    bool found = false;
    height = Call<GroundFunction>(game::kFindGround3D)({x, y, 1000.0f}, &found, nullptr);
    if (found && std::isfinite(height)) {
        return true;
    }
    if (VerticalLine(x, y, 1000.0f, -1000.0f, height)) {
        ++g_state.objects;
        return true;
    }
    return false;
}

// Roads: every surface within kRoadBand of the link height, the nearest
// chosen.
bool RoadGround(float x, float y, float reference, float& height) {
    float from = reference + kRoadBand;
    const float bottom = reference - kRoadBand;
    uint32_t count = 0;
    float surface = 0.0f;
    while (count < kMaxSurfaces && VerticalLine(x, y, from, bottom, surface)) {
        if (count++ == 0 || std::fabs(surface - reference) < std::fabs(height - reference)) {
            height = surface;
        }
        from = surface - kSurfaceGap;
    }
    if (count > 1) {
        ++g_state.layered;
    }
    return count != 0;
}

bool Sample(float x, float y, float reference, float& height) {
    return std::isfinite(reference) ? RoadGround(x, y, reference, height)
                                    : Ground(x, y, height);
}

bool Water(float x, float y, float& height) {
    float big = 0.0f, small = 0.0f;
    if (!Call<WaterFunction>(game::kGetWaterLevelNoWaves)(
            {x, y, 0.0f}, &height, &big, &small) || !std::isfinite(height)) {
        return false;
    }
    if (g_state.water++ == 0) {
        g_state.waterX = x;
        g_state.waterY = y;
    }
    return true;
}

bool Footprint(float x, float y, float reference, float& height) {
    constexpr float offsets[4][2] = {{-0.25f, 0}, {0.25f, 0}, {0, -0.25f}, {0, 0.25f}};
    float low = std::numeric_limits<float>::max();
    float high = std::numeric_limits<float>::lowest();
    float sum = 0.0f, samples[4] = {};
    uint32_t count = 0, mask = 0;
    for (uint32_t i = 0; i < 4; ++i) {
        if (Sample(x + offsets[i][0], y + offsets[i][1], reference, samples[i])) {
            low = std::min(low, samples[i]);
            high = std::max(high, samples[i]);
            sum += samples[i];
            ++count;
            mask |= 1u << i;
        }
    }
    g_state.lastProbeMask = mask;
    g_state.lastProbeX = x;
    g_state.lastProbeY = y;
    std::copy(samples, samples + 4, g_state.lastProbeHeights);
    if (count < 2 || high - low > 0.5f) {
        return false;
    }
    if (g_state.footprints++ == 0) {
        g_state.footprintX = x;
        g_state.footprintY = y;
        g_state.footprintMask = mask;
        std::copy(samples, samples + 4, g_state.footprintHeights);
    }
    height = sum / static_cast<float>(count);
    return true;
}

}  // namespace

void ResetProfileGround() {
    g_state = {};
}

float SampleProfileGround(float x, float y, bool fixedAltitude, float referenceHeight) {
    float height = 0.0f;
    const bool road = std::isfinite(referenceHeight);
    g_state.hasSource = road;
    g_state.sourceHint = referenceHeight;
    // A road never falls back to the water: a car does not drive on it.
    if (Sample(x, y, referenceHeight, height) || (!road && Water(x, y, height)) ||
        Footprint(x, y, referenceHeight, height)) {
        return Remember(height);
    }
    ++g_state.reloads;
    const Vector at = {x, y, road ? referenceHeight + 1.0f : 50.0f};
    Call<LoadSceneFunction>(game::kLoadSceneCollision)(at);
    Call<LoadSceneFunction>(game::kLoadScene)(at);
    if (Sample(x, y, referenceHeight, height) || Footprint(x, y, referenceHeight, height)) {
        return Remember(height);
    }
    if (g_state.misses++ == 0) {
        g_state.missingX = x;
        g_state.missingY = y;
    }
    g_state.invalid = g_state.invalid || !fixedAltitude;
    return 0.0f;
}

const ProfileGroundState& ProfileGround() {
    return g_state;
}

void LogProfileGround(const char* scene, bool fixedAltitude) {
    if (g_state.hasSource) {
        core::Log("profile: road ground %s link %.3f native %.3f, largest gap %.3f, "
                  "layered samples %u", scene, g_state.sourceHint, g_state.nativeHeight,
                  g_state.maxHintGap, g_state.layered);
    }
    core::Log("profile: ground misses %s %u, fixed altitude %u", scene, g_state.misses,
              fixedAltitude ? 1u : 0u);
    core::Log("profile: collision reloads %s %u", scene, g_state.reloads);
    core::Log("profile: water samples %s %u, first %.3f %.3f", scene, g_state.water,
              g_state.waterX, g_state.waterY);
    core::Log("profile: object ground samples %s %u", scene, g_state.objects);
    core::Log("profile: footprints %s %u, first %.3f %.3f mask %u: %.3f %.3f %.3f %.3f",
              scene, g_state.footprints, g_state.footprintX, g_state.footprintY,
              g_state.footprintMask, g_state.footprintHeights[0], g_state.footprintHeights[1],
              g_state.footprintHeights[2], g_state.footprintHeights[3]);
    core::Log("profile: last probes %s %.3f %.3f mask %u: %.3f %.3f %.3f %.3f",
              scene, g_state.lastProbeX, g_state.lastProbeY, g_state.lastProbeMask,
              g_state.lastProbeHeights[0], g_state.lastProbeHeights[1],
              g_state.lastProbeHeights[2], g_state.lastProbeHeights[3]);
}

}  // namespace autotest
