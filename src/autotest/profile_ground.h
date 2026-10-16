#pragma once

#include <cstdint>
#include <limits>

namespace autotest {

struct ProfileGroundState {
    uint32_t misses = 0;
    uint32_t reloads = 0;
    uint32_t water = 0;
    uint32_t objects = 0;
    uint32_t footprints = 0;
    uint32_t footprintMask = 0;
    float footprintX = 0.0f, footprintY = 0.0f;
    float footprintHeights[4] = {};
    uint32_t lastProbeMask = 0;
    float lastProbeX = 0.0f, lastProbeY = 0.0f;
    float lastProbeHeights[4] = {};
    // Roads: the last link height and ground, the largest difference between
    // them and the samples with more than one surface near the link.
    float sourceHint = 0.0f, nativeHeight = 0.0f, maxHintGap = 0.0f;
    uint32_t layered = 0;
    bool hasSource = false;
    float waterX = 0.0f, waterY = 0.0f;
    float missingX = 0.0f, missingY = 0.0f;
    bool invalid = false;
};

void ResetProfileGround();
float SampleProfileGround(float x, float y, bool fixedAltitude,
                          float referenceHeight = std::numeric_limits<float>::quiet_NaN());
const ProfileGroundState& ProfileGround();
void LogProfileGround(const char* scene, bool fixedAltitude);

}  // namespace autotest
