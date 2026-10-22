#include "autotest/cutscene_test.h"

#include "anim/load_hook.h"
#include "autotest/anim_dump.h"
#include "autotest/clothes_test.h"
#include "autotest/cutscene_dump.h"
#include "autotest/dump_text.h"
#include "autotest/test_messages.h"
#include "autotest/watchdog.h"
#include "core/call_redirect.h"
#include "core/file.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/audit_addresses.h"
#include "game/cutscene_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <windows.h>

#include <algorithm>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

namespace autotest {
namespace {

using NameFunction = void(__cdecl*)(const char*);
using GameFunction = void(__cdecl*)();
using ScriptFunction = void(__thiscall*)(void*);
using PlayerFunction = uint8_t*(__cdecl*)(int32_t);
using LoadSceneFunction = void(__cdecl*)(const game::RwV3d&);
using RequestSpecialModelFunction = void(__cdecl*)(int32_t, const char*, int32_t);

constexpr int32_t kDefaultSeconds = 5;
constexpr DWORD kLoadTimeoutMilliseconds = 60000;
constexpr DWORD kLogMilliseconds = 1000;
// Frames between one cutscene's deletion and the next load.
constexpr int32_t kGapFrames = 30;
constexpr int32_t kSpecialSlots = 10;

enum class Kind { kSpecial, kModel, kCutscene };

struct Entry {
    Kind kind;
    std::string name;
    int32_t seconds = kDefaultSeconds;
    int32_t area = -1;
};

enum class Phase { kStart, kLoading, kStarting, kPlaying, kGap, kDone };

std::vector<Entry> g_plan;
size_t g_next = 0;
Phase g_phase = Phase::kStart;
DWORD g_phaseStart = 0;
DWORD g_lastLog = 0;
int32_t g_gap = 0;
bool g_holdScripts = false;
ScriptFunction g_scriptsProcess = nullptr;
int32_t g_previousArea = -1;
uint8_t g_previousPlayerArea = 0;

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

bool ReadPlan(const std::wstring& path) {
    std::vector<uint8_t> bytes;
    if (!core::ReadWholeFile(path, bytes)) {
        core::Log("autotest: cannot read the cutscene plan %s", core::Narrow(path).c_str());
        return false;
    }
    std::istringstream text(std::string(bytes.begin(), bytes.end()));
    std::string line;
    while (std::getline(text, line)) {
        line.erase(std::min(line.find('#'), line.size()));
        std::istringstream fields(line);
        std::string word;
        Entry entry{Kind::kCutscene};
        if (!(fields >> word >> entry.name)) {
            continue;
        }
        entry.kind = word == "special" ? Kind::kSpecial
                     : word == "model" ? Kind::kModel
                                       : Kind::kCutscene;
        fields >> entry.seconds;
        int32_t area = -1;
        if (fields >> area) {
            if (area < 0 || area > game::kLastInteriorArea) {
                core::Log("autotest: cutscene area must be 0-%d", game::kLastInteriorArea);
                return false;
            }
            entry.area = area;
        }
        g_plan.push_back(entry);
    }
    core::Log("autotest: cutscene plan of %u entries", static_cast<unsigned>(g_plan.size()));
    return !g_plan.empty();
}

void __fastcall ScriptsProcessHook(void* script, void*) {
    static bool reported = false;
    if (!g_holdScripts) {
        g_scriptsProcess(script);
    } else if (!reported) {
        reported = true;
        core::Log("autotest: mission scripts held at script-thread call");
    }
}

void Release(int32_t modelId) {
    void* modelInfo = game::ModelInfo(modelId);
    game::SetModelIsDeletable(modelId);
    if (!modelInfo || game::ModelRefCount(modelInfo) != 0) {
        return;
    }
    const int32_t txd = game::ModelTxdIndex(modelInfo);
    game::RemoveModel(modelId);
    if (game::TxdDictionary(txd) && game::TxdRefCount(txd) == 0) {
        game::RemoveModel(game::kTxdStreamingBase + txd);
    }
}

// Loads every special and model entry by name the way scripts and the
// cutscene manager do, dumps and releases it.
bool TestNamedModels() {
    const auto request =
        reinterpret_cast<RequestSpecialModelFunction>(game::kRequestSpecialModel.address);
    int32_t special = 0;
    int32_t object = 0;
    for (const Entry& entry : g_plan) {
        if (entry.kind == Kind::kCutscene) {
            continue;
        }
        if (!ProcessTestMessages()) {
            return false;
        }
        const bool isSpecial = entry.kind == Kind::kSpecial;
        const int32_t modelId =
            isSpecial ? game::kFirstSpecialCharacter + special++ % kSpecialSlots
                      : game::kFirstCutsceneObject + object++ % game::kCutsceneObjectSlots;
        const DWORD start = GetTickCount();
        request(modelId, entry.name.c_str(), game::kStreamingGameRequired);
        game::LoadAllRequestedModels(false);
        DumpNamedModel(((isSpecial ? "special " : "model ") + entry.name).c_str(), modelId);
        Release(modelId);
        core::Log("autotest: %s done in %lu ms", entry.name.c_str(), GetTickCount() - start);
    }
    return true;
}

bool EnterArea(const Entry& entry) {
    if (entry.area < 0) {
        return true;
    }
    auto* player = reinterpret_cast<PlayerFunction>(game::kFindPlayerPed.address)(-1);
    if (!player) {
        core::Log("autotest: FAILED: no player for cutscene area");
        return false;
    }
    g_previousArea = At<int32_t>(game::kCurrentArea);
    g_previousPlayerArea = player[game::kEntityAreaCode];
    At<int32_t>(game::kCurrentArea) = entry.area;
    player[game::kEntityAreaCode] = static_cast<uint8_t>(entry.area);
    core::Log("autotest: cutscene %s area %d, previous area %d", entry.name.c_str(),
              entry.area, g_previousArea);
    return true;
}

void RestoreArea() {
    if (g_previousArea < 0) {
        return;
    }
    At<int32_t>(game::kCurrentArea) = g_previousArea;
    if (auto* player = reinterpret_cast<PlayerFunction>(game::kFindPlayerPed.address)(-1)) {
        player[game::kEntityAreaCode] = g_previousPlayerArea;
    }
    core::Log("autotest: cutscene area restored to %d", g_previousArea);
    g_previousArea = -1;
}

void LogCamera() {
    const auto matrix = At<uintptr_t>(game::kTheCamera + game::kPlaceableMatrix);
    const float* position =
        matrix ? reinterpret_cast<const float*>(matrix + game::kMatrixPosition) : nullptr;
    core::Log("autotest: cutscene time %.2f running %d camera %.2f %.2f %.2f",
              At<float>(game::kCutsceneTimer), At<bool>(game::kCutsceneRunning) ? 1 : 0,
              position ? position[0] : 0.0f, position ? position[1] : 0.0f,
              position ? position[2] : 0.0f);
}

bool NextCutscene() {
    while (g_next < g_plan.size() && g_plan[g_next].kind != Kind::kCutscene) {
        ++g_next;
    }
    return g_next < g_plan.size();
}

void StartLoad(DWORD now) {
    const Entry& entry = g_plan[g_next];
    if (!EnterArea(entry)) {
        g_phase = Phase::kDone;
        game::RequestQuit();
        return;
    }
    core::Log("autotest: cutscene %s loading", entry.name.c_str());
    reinterpret_cast<NameFunction>(game::kLoadCutsceneData.address)(entry.name.c_str());
    if (entry.area >= 0) {
        const auto& position = At<game::RwV3d>(game::kCutsceneOffset);
        reinterpret_cast<LoadSceneFunction>(game::kLoadScene.address)(position);
    }
    g_phase = Phase::kLoading;
    g_phaseStart = now;
}

void Finish(const char* outcome, DWORD now) {
    const Entry& entry = g_plan[g_next];
    reinterpret_cast<GameFunction>(game::kDeleteCutsceneData.address)();
    RestoreArea();
    core::Log("autotest: cutscene %s %s after %lu ms", entry.name.c_str(), outcome,
              now - g_phaseStart);
    ++g_next;
    g_phase = Phase::kGap;
    g_gap = kGapFrames;
}

void StepLoading(DWORD now) {
    const Entry& entry = g_plan[g_next];
    if (At<int32_t>(game::kCutsceneLoadStatus) == game::kCutsceneLoaded) {
        core::Log("autotest: cutscene %s loaded in %lu ms", entry.name.c_str(),
                  now - g_phaseStart);
        DumpCutscene(entry.name.c_str());
        const int32_t count = At<int32_t>(game::kCutsceneLoadObjectCount);
        for (int32_t i = 0; i < count; ++i) {
            const int32_t modelId = At<int32_t>(game::kCutsceneModelIndices + 4 * i);
            if (!At<bool>(game::kCutsceneRepeatObject + i)) {
                const std::string label = "cutscene " + entry.name + Format(" object %d", i);
                DumpNamedModel(label.c_str(), modelId);
            }
        }
        reinterpret_cast<GameFunction>(game::kStartCutscene.address)();
        g_phase = Phase::kStarting;
        g_phaseStart = GetTickCount();
        return;
    }
    if (now - g_phaseStart >= kLoadTimeoutMilliseconds) {
        Finish("NOT LOADED", now);
    }
}

void StepStarting(DWORD now) {
    if (At<bool>(game::kCutsceneRunning)) {
        g_phase = Phase::kPlaying;
        g_phaseStart = now;
        g_lastLog = now;
        core::Log("autotest: cutscene %s native playback started", g_plan[g_next].name.c_str());
        LogCamera();
    } else if (now - g_phaseStart >= kLoadTimeoutMilliseconds) {
        Finish("FAILED TO START", now);
    }
}

void StepPlaying(DWORD now) {
    if (now - g_lastLog >= kLogMilliseconds) {
        LogCamera();
        g_lastLog = now;
    }
    const Entry& entry = g_plan[g_next];
    if (now - g_phaseStart >= static_cast<DWORD>(entry.seconds) * 1000) {
        LogCamera();
        Finish("played", now);
    }
}

}  // namespace

bool StartCutsceneTest(const std::wstring& planPath) {
    const core::CodeSite* sites[] = {&game::kLoadCutsceneData, &game::kStartCutscene,
                                     &game::kDeleteCutsceneData, &game::kRequestSpecialModel};
    for (const core::CodeSite* site : sites) {
        if (!core::VerifySite(*site)) {
            return false;
        }
    }
    if (!ReadPlan(planPath)) {
        return false;
    }
    if (std::any_of(g_plan.begin(), g_plan.end(), [](const Entry& e) { return e.area >= 0; })) {
        for (const core::PatternSite* site : {&game::kFindPlayerPed, &game::kLoadScene}) {
            if (!core::VerifyPattern(*site)) {
                return false;
            }
        }
    }
    if (!core::RedirectCall(game::kScriptsProcessCall,
                           reinterpret_cast<void*>(&ScriptsProcessHook),
                           reinterpret_cast<void**>(&g_scriptsProcess))) {
        return false;
    }
    anim::SetLoadObserver(&DumpAnimationBlock);
    return true;
}

bool RunCutsceneTestFrame() {
    const DWORD now = GetTickCount();
    switch (g_phase) {
    case Phase::kStart:
        StopWatchdog();
        g_holdScripts = true;
        if (!PrepareCutscenePlayer()) {
            game::RequestQuit();
            return false;
        }
        if (!TestNamedModels()) {
            return false;
        }
        g_phase = NextCutscene() ? Phase::kGap : Phase::kDone;
        g_gap = 1;
        break;
    case Phase::kGap:
        if (--g_gap <= 0) {
            if (NextCutscene()) {
                StartLoad(now);
            } else {
                g_phase = Phase::kDone;
            }
        }
        break;
    case Phase::kLoading:
        StepLoading(now);
        break;
    case Phase::kStarting:
        StepStarting(now);
        break;
    case Phase::kPlaying:
        StepPlaying(now);
        break;
    case Phase::kDone:
        break;
    }
    return g_phase == Phase::kDone;
}

}  // namespace autotest
