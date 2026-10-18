#include "autotest/edited_clip_test.h"

#include "anim/anim_blocks.h"
#include "anim/library.h"
#include "autotest/screenshot.h"
#include "core/file.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/anim_addresses.h"
#include "game/edited_clip_addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/object_api.h"
#include "game/pose_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace autotest {
namespace {

bool g_enabled = false;
bool g_started = false;
bool g_done = false;
bool g_failed = false;
bool g_taskStarted = false;
bool g_settling = false;
void* g_hierarchy = nullptr;
uint32_t g_since = 0;
int g_sample = 0;
int32_t g_block = -1;
float g_previousTime = 0;
std::wstring g_shots;
std::array<float, 4> g_expected = {};
alignas(4) std::array<uint8_t, game::kPoseScriptSize> g_script = {};
std::vector<uint8_t> g_code;

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

uint32_t Now() {
    return *reinterpret_cast<const uint32_t*>(game::kGameTime);
}

template <typename T>
void Append(T value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    g_code.insert(g_code.end(), bytes, bytes + sizeof(value));
}

void Integer(int32_t value) {
    Append(game::kEditedClipInteger);
    Append(value);
}

void Text(const char* value) {
    const auto length = static_cast<uint8_t>(std::strlen(value));
    Append(game::kEditedClipText);
    Append(length);
    g_code.insert(g_code.end(), value, value + length);
}

void Script(bool play) {
    using Find = void*(__cdecl*)(int32_t);
    using Ref = int32_t(__cdecl*)(void*);
    void* ped = reinterpret_cast<Find>(game::kFindPlayerPed.address)(-1);
    g_code.clear();
    Append(play ? game::kEditedClipPlayCommand : game::kEditedClipClearCommand);
    Integer(reinterpret_cast<Ref>(game::kPosePedRef.address)(ped));
    if (play) {
        Text("Barserve_loop");
        Text("bar");
        Append(game::kEditedClipFloat);
        Append(8.0f);
        for (int32_t value : {1, 0, 0, 0, -1}) {
            Integer(value);
        }
    }
    using Process = void(__thiscall*)(void*);
    reinterpret_cast<Process>(game::kPoseScriptInit.address)(g_script.data());
    Field<uint8_t*>(g_script.data(), game::kPoseScriptBaseIp) = g_code.data();
    Field<uint8_t*>(g_script.data(), game::kPoseScriptIp) = g_code.data();
    reinterpret_cast<Process>(game::kPoseScriptStep.address)(g_script.data());
}

void* Clump() {
    using Find = uint8_t*(__cdecl*)(int32_t);
    auto* ped = reinterpret_cast<Find>(game::kFindPlayerPed.address)(-1);
    return ped ? Field<void*>(ped, game::kEntityRwObject) : nullptr;
}

uint8_t* Association() {
    using First = uint8_t*(__cdecl*)(void*);
    void* clump = Clump();
    auto* a = clump
                  ? reinterpret_cast<First>(game::kClumpFirstAssociation.address)(clump) : nullptr;
    for (unsigned i = 0; a && i < 64; ++i) {
        if (Field<void*>(a, game::kEditedClipHierarchy) == g_hierarchy) {
            return a;
        }
        auto* next = Field<uint8_t*>(a, game::kAssociationLink);
        a = next ? next - game::kAssociationLink : nullptr;
    }
    return nullptr;
}

bool ExpectedKey(int32_t block) {
    const auto* bound = anim::FindBoundBlock(block);
    std::vector<uint8_t> bytes;
    anim::Library library;
    std::string error;
    if (!bound || !core::ReadWholeFile(bound->glbPath, bytes) ||
        !anim::ReadLibrary(bytes.data(), bytes.size(), library, error)) {
        core::Log("edited clip: FAILED served library: %s", error.c_str());
        return false;
    }
    core::Log("edited clip: served library %ls", bound->glbPath.c_str());
    for (const auto& clip : library.clips) {
        if (clip.name != "Barserve_loop") {
            continue;
        }
        for (const auto& sequence : clip.sequences) {
            if (sequence.boneTag == game::kEditedClipBone && !sequence.keys.empty()) {
                std::copy_n(sequence.keys[0].rotation, 4, g_expected.begin());
                core::Log("edited clip: expected bone %d key %.6f %.6f %.6f %.6f",
                          game::kEditedClipBone, g_expected[0], g_expected[1],
                          g_expected[2], g_expected[3]);
                return true;
            }
        }
    }
    core::Log("edited clip: FAILED exported clip or bone not found (%u clips)",
              static_cast<unsigned>(library.clips.size()));
    return false;
}

bool CheckKey() {
    const auto count = Field<uint16_t>(g_hierarchy, game::kAnimationSequenceCount);
    auto* sequences = Field<uint8_t*>(g_hierarchy, game::kAnimationSequences);
    for (uint16_t i = 0; sequences && i < count; ++i) {
        auto* sequence = sequences + i * game::kSequenceSize;
        const auto flags = Field<uint8_t>(sequence, game::kSequenceFlags);
        if (!(flags & game::kSequenceBoneTag) ||
            Field<int16_t>(sequence, game::kEditedClipSequenceBinding) != game::kEditedClipBone) {
            continue;
        }
        auto* frames = Field<uint8_t*>(sequence, game::kSequenceFrames);
        if (!frames || !Field<uint16_t>(sequence, game::kSequenceFrameCount)) {
            return false;
        }
        std::array<float, 4> actual = {};
        bool ok = true;
        for (size_t j = 0; j < 4; ++j) {
            actual[j] = (flags & game::kSequenceCompressed)
                            ? reinterpret_cast<int16_t*>(frames)[j] /
                                  game::kEditedClipRotationScale
                            : reinterpret_cast<float*>(frames)[j];
            ok = ok && std::isfinite(actual[j]) &&
                 std::fabs(actual[j] - g_expected[j]) < 0.001f;
        }
        core::Log("edited clip: native bone %d key %s %.6f %.6f %.6f %.6f",
                  game::kEditedClipBone, ok ? "PASS" : "FAILED", actual[0], actual[1],
                  actual[2], actual[3]);
        return ok;
    }
    return false;
}

bool Begin() {
    const int32_t index = anim::FindBlockIndex("bar");
    if (index < 0 || index >= game::kAnimBlockCount || !ExpectedKey(index)) {
        return false;
    }
    g_block = index;
    game::RequestModel(game::kIfpBase + index, game::kStreamingGameRequired);
    game::LoadAllRequestedModels(false);
    auto* block = reinterpret_cast<uint8_t*>(game::kAnimBlocks + index * game::kAnimBlockSize);
    if (!Field<uint8_t>(block, game::kAnimBlockLoaded)) {
        core::Log("edited clip: FAILED block %d not loaded", index);
        return false;
    }
    const auto first = Field<int32_t>(block, game::kAnimBlockFirstAnimation);
    const auto count = Field<uint32_t>(block, game::kAnimBlockAnimationCount);
    const auto hash = game::UppercaseKey("Barserve_loop");
    core::Log("edited clip: block %d first %d count %u hash %08X", index, first, count, hash);
    for (uint32_t i = 0; i < count; ++i) {
        auto* h = reinterpret_cast<void*>(game::kAnimations + (first + i) * game::kAnimationSize);
        if (Field<uint32_t>(h, game::kEditedClipNameHash) == hash) {
            g_hierarchy = h;
            break;
        }
    }
    if (!g_hierarchy || !Clump() || !CheckKey()) {
        core::Log("edited clip: FAILED native hierarchy or key");
        return false;
    }
    Script(true);
    g_taskStarted = true;
    core::Log("edited clip: native named-animation task assigned");
    return true;
}

bool Finish() {
    if (g_taskStarted) {
        Script(false);
        g_taskStarted = false;
    }
    if (g_block >= 0) {
        game::SetModelIsDeletable(game::kIfpBase + g_block);
    }
    core::Log("edited clip: all samples %s", g_failed ? "FAILED" : "PASS");
    g_done = true;
    return true;
}

}  // namespace

bool PrepareEditedClipTest() {
    wchar_t enabled[8] = {};
    const auto n = GetEnvironmentVariableW(L"RESOURCESYSTEM_EDITED_CLIP_TEST", enabled, 8);
    if (!n) {
        return true;
    }
    wchar_t shots[MAX_PATH] = {};
    if (n != 1 || enabled[0] != L'1' ||
        GetEnvironmentVariableW(L"RESOURCESYSTEM_EDITED_CLIP_SHOTS", shots, MAX_PATH) >= MAX_PATH ||
        !core::VerifyPattern(game::kClumpFirstAssociation)) {
        return false;
    }
    for (const auto* site : {&game::kPoseScriptInit, &game::kPoseScriptStep,
                             &game::kPosePedRef}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    g_shots = shots;
    g_enabled = true;
    return true;
}

bool RunEditedClipTest() {
    if (!g_enabled || g_done) {
        return true;
    }
    if (!g_started) {
        if (!g_settling) {
            g_settling = true;
            g_since = Now();
            core::Log("edited clip: waiting for actor to settle after scene placement");
        }
        if (Now() - g_since < 4000) {
            return false;
        }
        g_started = true;
        g_failed = !Begin();
        g_since = Now();
        if (g_failed) {
            core::Log("edited clip: FAILED setup or native key");
            return Finish();
        }
    }
    if (Now() - g_since < 500) {
        return false;
    }
    auto* a = Association();
    const float time = a ? Field<float>(a, game::kEditedClipTime) : 0;
    const float weight = a ? Field<float>(a, game::kAssociationBlendAmount) : 0;
    const bool ok = a && std::isfinite(time) && time > 0 && weight > 0.9f &&
                    (!g_sample || std::fabs(time - g_previousTime) > 0.05f);
    core::Log("edited clip: sample %d %s time %.6f weight %.6f", g_sample,
              ok ? "PASS" : "FAILED", time, weight);
    g_failed = g_failed || !ok;
    if (!g_shots.empty()) {
        g_failed = !SaveBackBuffer(g_shots + L"/" + std::to_wstring(g_sample) + L".png") ||
                   g_failed;
    }
    g_previousTime = time;
    ++g_sample;
    g_since = Now();
    return g_sample == 4 ? Finish() : false;
}

}  // namespace autotest
