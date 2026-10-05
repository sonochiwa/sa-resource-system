#include "autotest/siren_test.h"

#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/render_test_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <cstdio>
#include <iterator>
#include <map>
#include <set>
#include <string>

namespace autotest {
namespace {

// The siren lights change colour every 256 ms and repeat after 1024 ms
// (CAutomobile::PreRender); two whole cycles are recorded.
constexpr uint32_t kSirenMilliseconds = 2100;

struct Vector {
    float x, y, z;
};

using EntityFunction = void(__thiscall*)(void*);
using FadeStatusFunction = int32_t(__thiscall*)(void*);
using RegisterCoronaFunction = void(__cdecl*)(uint32_t, void*, uint8_t, uint8_t, uint8_t, uint8_t,
                                              const Vector*, float, float, uint8_t, uint8_t,
                                              uint8_t, uint8_t, uint8_t, float, bool, float,
                                              bool, float, bool, bool);

// The stock car first, then its clone.
uint8_t* g_cars[2] = {};
const char* g_paths[2] = {};
RegisterCoronaFunction g_registerCorona = nullptr;
// Every RegisterCorona call, and those attached to each car.
uint32_t g_coronaCalls = 0;
uint32_t g_attachedCalls[2] = {};
// The siren lights each car registered per game frame: light number,
// position relative to the car, colour and size.
std::map<int32_t, std::set<std::string>> g_lights[2];
// Frames in which the game's renderer pre-rendered each car, and how many
// frames had the screen faded out or a cutscene running.
std::set<int32_t> g_rendererFrames[2];
int32_t g_frames = 0;
int32_t g_fadedFrames = 0;
int32_t g_cutsceneFrames = 0;
bool g_probePreRender = false;
bool g_started = false;
int32_t g_frame = 0;
uint32_t g_start = 0;

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

uint32_t Now() {
    return At<uint32_t>(game::kGameTime);
}

// Records the siren lights: coronas attached to a car with the IDs
// CAutomobile::PreRender gives them (vehicle + 0x15 + light, whatever code
// made the call); the position is relative to the car.
void __cdecl RegisterCoronaHook(uint32_t id, void* attachTo, uint8_t r, uint8_t g, uint8_t b,
                                uint8_t alpha, const Vector* pos, float size, float farClip,
                                uint8_t type, uint8_t flare, uint8_t reflection, uint8_t los,
                                uint8_t trail, float normalAngle, bool neonFade, float pull,
                                bool fullBright, float fadeSpeed, bool onlyFromBelow,
                                bool whiteCore) {
    ++g_coronaCalls;
    for (size_t i = 0; i < std::size(g_cars); ++i) {
        if (!g_started || !g_cars[i] || attachTo != g_cars[i]) {
            continue;
        }
        ++g_attachedCalls[i];
        const auto car = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(attachTo));
        const uint32_t light = id - car - game::kSirenCoronaIdBase;
        if (light >= game::kSirenLightCount) {
            continue;
        }
        char key[96];
        std::snprintf(key, sizeof(key),
                      "light %u pos=(%.4f %.4f %.4f) rgba=%u,%u,%u,%u size=%.3f", light,
                      pos->x, pos->y, pos->z, r, g, b, alpha, size);
        g_lights[i][g_frame].insert(key);
        if (!g_probePreRender) {
            g_rendererFrames[i].insert(g_frame);
        }
    }
    g_registerCorona(id, attachTo, r, g, b, alpha, pos, size, farClip, type, flare, reflection,
                     los, trail, normalAngle, neonFade, pull, fullBright, fadeSpeed,
                     onlyFromBelow, whiteCore);
}

std::string Joined(const std::set<std::string>& values) {
    std::string text;
    for (const std::string& value : values) {
        text += (text.empty() ? "" : "; ") + value;
    }
    return text.empty() ? "none" : text;
}

// Idle (0x53E920) pre-renders nothing while the screen is faded out, and
// CRenderer::PreRender reaches only the entities of its render lists, so
// the check calls each car's own PreRender in every frame: both register
// their lights at the same game time, whatever the camera and the mission
// script do.
void PreRenderCars() {
    ++g_frames;
    const auto fadeStatus =
        reinterpret_cast<FadeStatusFunction>(game::kGetScreenFadeStatus.address);
    g_fadedFrames +=
        fadeStatus(reinterpret_cast<void*>(game::kTheCamera)) == game::kScreenFadedOut ? 1 : 0;
    g_cutsceneFrames += At<bool>(game::kCutsceneRunning) ? 1 : 0;
    g_probePreRender = true;
    for (uint8_t* car : g_cars) {
        if (car) {
            const auto* vtable = Field<const uintptr_t*>(car, 0);
            reinterpret_cast<EntityFunction>(vtable[game::kEntityPreRenderSlot])(car);
        }
    }
    g_probePreRender = false;
}

// The colour of each light depends on the game time only, so in a frame in
// which both cars were pre-rendered they register the same lights.
void Compare() {
    std::set<std::string> all[2];
    for (size_t i = 0; i < std::size(g_cars); ++i) {
        for (const auto& [frame, lights] : g_lights[i]) {
            all[i].insert(lights.begin(), lights.end());
        }
        core::Log("new vehicle test: %s: %u coronas attached to it of %u registered; siren "
                  "lights in %u frames (%u pre-rendered by the game): %s",
                  g_paths[i] ? g_paths[i] : "?", g_attachedCalls[i], g_coronaCalls,
                  static_cast<unsigned>(g_lights[i].size()),
                  static_cast<unsigned>(g_rendererFrames[i].size()), Joined(all[i]).c_str());
    }
    core::Log("new vehicle test: %d siren frames, the screen faded out in %d, a cutscene "
              "running in %d",
              g_frames, g_fadedFrames, g_cutsceneFrames);
    if (!g_cars[0] || !g_cars[1] || all[0].empty()) {
        core::Log("new vehicle test: %s registered no siren light; siren NOT TESTED",
                  g_paths[0] ? g_paths[0] : "?");
        return;
    }
    int32_t compared = 0;
    int32_t differing = 0;
    for (const auto& [frame, lights] : g_lights[0]) {
        const auto clone = g_lights[1].find(frame);
        if (clone == g_lights[1].end()) {
            continue;
        }
        ++compared;
        if (clone->second != lights && ++differing <= 3) {
            core::Log("new vehicle test: frame %d: %s %s; %s %s", frame, g_paths[0],
                      Joined(lights).c_str(), g_paths[1], Joined(clone->second).c_str());
        }
    }
    const bool same = compared > 0 && differing == 0 && all[0] == all[1];
    core::Log("new vehicle test: %s siren lights %s %s's (%d frames with both cars, %d "
              "differ; %u distinct lights against %u)",
              g_paths[1], same ? "match" : "DO NOT MATCH", g_paths[0], compared, differing,
              static_cast<unsigned>(all[1].size()), static_cast<unsigned>(all[0].size()));
}

}  // namespace

bool PrepareSirenTest() {
    if (!core::VerifyPattern(game::kGetScreenFadeStatus)) {
        core::Log("new vehicle test: unexpected code, siren check not started");
        return false;
    }
    if (!core::CreatePatternHook(game::kRegisterCorona,
                                 reinterpret_cast<void*>(&RegisterCoronaHook),
                                 reinterpret_cast<void**>(&g_registerCorona))) {
        core::Log("new vehicle test: CCoronas::RegisterCorona not hooked, not started");
        return false;
    }
    return true;
}

void StartSirenTest(uint8_t* stock, const char* stockPath, uint8_t* clone,
                    const char* clonePath) {
    g_cars[0] = stock;
    g_cars[1] = clone;
    g_paths[0] = stockPath;
    g_paths[1] = clonePath;
    for (uint8_t* car : g_cars) {
        if (car) {
            Field<uint8_t>(car, game::kVehicleSirenByte) |= game::kVehicleSirenBit;
        }
    }
    g_started = true;
    g_start = Now();
}

bool RunSirenTest(int32_t frame) {
    g_frame = frame;
    if (Now() - g_start >= kSirenMilliseconds) {
        Compare();
        g_started = false;
        return true;
    }
    PreRenderCars();
    return false;
}

}  // namespace autotest
