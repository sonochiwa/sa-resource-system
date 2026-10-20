#include "autotest/autotest.h"

#include "autotest/anim_test.h"
#include "autotest/clothes_test.h"
#include "autotest/cutscene_test.h"
#include "autotest/model_test.h"
#include "autotest/perf_test.h"
#include "autotest/pose_test.h"
#include "autotest/reload_pass.h"
#include "autotest/save_start.h"
#include "autotest/test_messages.h"
#include "autotest/texture_set_dump.h"
#include "autotest/upgrade_test.h"
#include "autotest/watchdog.h"
#include "core/file.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/module.h"
#include "core/patch.h"
#include "game/addresses.h"
#include "game/debug_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "streaming/streaming_hooks.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace autotest {
namespace {

constexpr wchar_t kVariable[] = L"RESOURCESYSTEM_AUTOTEST";
constexpr wchar_t kAllVehicles[] = L"all-vehicles";
constexpr wchar_t kAllPeds[] = L"all-peds";
// The animation test of anim_test.h instead of a model list.
constexpr wchar_t kAnimations[] = L"anims";
constexpr wchar_t kPoses[] = L"poses";
// The performance test of perf_test.h.
constexpr wchar_t kPerf[] = L"perf";
// "all-vehicles" and "all-peds" take every model ID of that kind, those the
// content adds included, except the player (0, built from clothes) and the
// special character slots 290-299, which scripts fill by name.
constexpr int32_t kPlayerModel = 0;
constexpr int32_t kFirstSpecialSlot = 290;
constexpr int32_t kLastSpecialSlot = 299;
// A list line "stay <seconds>" keeps the new game running after the dumps.
constexpr char kStayDirective[] = "stay ";
// How often the game time left is logged while staying.
constexpr DWORD kStayReportMs = 30000;

using GameFunction = void(__cdecl*)();

GameFunction g_updatePads = nullptr;
GameFunction g_gameProcess = nullptr;
std::wstring g_listSource;
bool g_done = false;
bool g_reloading = false;
bool g_cutsceneTest = false;
DWORD g_staySeconds = 0;
DWORD g_stayEnd = 0;
// Special character slots the model list names ("290 hern"): the slot is
// loaded with that IMG model, as a script's LOAD_SPECIAL_CHARACTER does.
std::map<int32_t, std::string> g_slotNames;

std::wstring ReadVariable() {
    wchar_t value[MAX_PATH] = {};
    const DWORD length = GetEnvironmentVariableW(kVariable, value, MAX_PATH);
    return length > 0 && length < MAX_PATH ? std::wstring(value, length) : std::wstring();
}

std::vector<int32_t> ModelsOfKind(bool (*isKind)(void*)) {
    std::vector<int32_t> models;
    for (int32_t id = 0; id < game::kTxdStreamingBase; ++id) {
        void* modelInfo = game::ModelInfo(id);
        const bool special = id >= kFirstSpecialSlot && id <= kLastSpecialSlot;
        if (modelInfo && isKind(modelInfo) && id != kPlayerModel && !special) {
            models.push_back(id);
        }
    }
    return models;
}

std::vector<int32_t> ReadModelList(const std::wstring& source) {
    if (source == kAllVehicles) {
        return ModelsOfKind(game::IsVehicleModel);
    }
    if (source == kAllPeds) {
        return ModelsOfKind(game::IsPedModel);
    }
    std::vector<uint8_t> bytes;
    if (!core::ReadWholeFile(source, bytes)) {
        core::Log("autotest: cannot read %s", core::Narrow(source).c_str());
        return {};
    }
    std::vector<int32_t> models;
    const std::string text(bytes.begin(), bytes.end());
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        end = end == std::string::npos ? text.size() : end;
        std::string line = text.substr(start, end - start);
        line.erase(std::min(line.find('#'), line.size()));
        if (line.rfind(kStayDirective, 0) == 0) {
            g_staySeconds = std::strtoul(line.c_str() + sizeof(kStayDirective) - 1, nullptr, 10);
            start = end + 1;
            continue;
        }
        char* parsed = nullptr;
        const long id = std::strtol(line.c_str(), &parsed, 10);
        if (parsed != line.c_str()) {
            models.push_back(static_cast<int32_t>(id));
            std::string name(parsed);
            name.erase(0, std::min(name.find_first_not_of(" \t"), name.size()));
            name.erase(std::min(name.find_first_of(" \t\r"), name.size()));
            if (!name.empty()) {
                g_slotNames[static_cast<int32_t>(id)] = name;
            }
        }
        start = end + 1;
    }
    return models;
}

// The world objects of the list the new game has already streamed in stay
// loaded until their turn. The world renders night colours into their
// prelight (CCustomBuildingDNPipeline::PreRenderUpdate); a copy the streaming
// code evicts and reloads while other models load holds its day colours
// instead, so the dump would depend on how much memory the run had used.
void KeepResidentObjects(const std::vector<int32_t>& models) {
    size_t kept = 0;
    for (const int32_t modelId : models) {
        void* modelInfo = game::ModelInfo(modelId);
        if (modelInfo && IsObjectModel(modelInfo) && game::ModelClump(modelInfo)) {
            game::RequestModel(modelId, game::kStreamingGameRequired);
            ++kept;
        }
    }
    core::Log("autotest: %u listed objects already loaded; kept until dumped",
              static_cast<unsigned>(kept));
}

// Quits, or keeps the game running for the list's stay directive.
void Finish() {
    if (g_staySeconds > 0) {
        core::Log("autotest: staying in the game for %lu s", g_staySeconds);
        g_stayEnd = GetTickCount() + g_staySeconds * 1000;
        return;
    }
    core::Log("autotest: finished");
    game::RequestQuit();
}

// Runs at the start of the first frame of the new game, before anything in
// it spawns vehicles, so every model is dumped as it loaded; the reload pass
// of a model list follows (reload_pass.h).
void RunAll() {
    g_done = true;
    StopWatchdog();
    if (g_listSource == kTextureSetsTest) {
        core::Log("autotest: texture sets");
        DumpTextureSets();
    } else if (g_listSource == kClothesTest) {
        core::Log("autotest: clothes");
        RunClothesTest();
    } else if (g_listSource == kUpgradeTest) {
        core::Log("autotest: upgrades");
        RunUpgradeTest();
    } else {
        const std::vector<int32_t> models = ReadModelList(g_listSource);
        core::Log("autotest: %u models", static_cast<unsigned>(models.size()));
        if (models.empty() && g_staySeconds == 0) {
            core::Log("autotest: FAILED: no models selected; use all-peds, all-vehicles "
                      "or a non-empty model list");
            game::RequestQuit();
            return;
        }
        KeepResidentObjects(models);
        for (const int32_t modelId : models) {
            if (!ProcessTestMessages()) {
                return;
            }
            const auto slot = g_slotNames.find(modelId);
            TestModel(modelId, slot == g_slotNames.end() ? std::string() : slot->second);
        }
        StartReloadPass(models, g_slotNames);
        g_reloading = true;
        return;
    }
    Finish();
}

// The game plays on with the world streaming around the player; the loader
// logs every model it builds meanwhile.
void Stay() {
    static DWORD lastReport = GetTickCount();
    const DWORD now = GetTickCount();
    if (static_cast<int32_t>(now - g_stayEnd) >= 0) {
        g_stayEnd = 0;
        core::Log("autotest: finished");
        game::RequestQuit();
    } else if (now - lastReport >= kStayReportMs) {
        lastReport = now;
        core::Log("autotest: %lu s left in the game", (g_stayEnd - now) / 1000);
    }
}

// Logs where an access violation happened, with the code addresses found on
// the stack, so a crash during the run can be located with the PDB.
LONG CALLBACK LogAccessViolation(EXCEPTION_POINTERS* exception) {
    constexpr size_t kStackWords = 256;
    const EXCEPTION_RECORD& record = *exception->ExceptionRecord;
    if (record.ExceptionCode != EXCEPTION_ACCESS_VIOLATION) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const auto plugin = reinterpret_cast<uintptr_t>(core::SelfModule());
    core::Log("autotest: access violation at 0x%08X (plugin base 0x%08X) reading 0x%08X",
              static_cast<unsigned>(reinterpret_cast<uintptr_t>(record.ExceptionAddress)),
              static_cast<unsigned>(plugin),
              static_cast<unsigned>(record.ExceptionInformation[1]));
    const auto* stack = reinterpret_cast<const uintptr_t*>(exception->ContextRecord->Esp);
    for (size_t i = 0; i < kStackWords && core::IsReadable(reinterpret_cast<uintptr_t>(stack + i),
                                                          sizeof(uintptr_t)); ++i) {
        const uintptr_t value = stack[i];
        const bool game = value >= 0x401000 && value < 0x1000000;
        const bool own = value >= plugin && value < plugin + 0x400000;
        if (game || own) {
            core::Log("autotest:   stack 0x%08X", static_cast<unsigned>(value));
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

// Each game state the skip passes through is logged once, so a run that does
// not reach the game shows where it stopped.
void __cdecl UpdatePadsHook() {
    static int32_t lastState = -1;
    SetMainThread(GetCurrentThreadId());
    const int32_t state = game::GameState();
    if (state != lastState) {
        core::Log("autotest: CPad::UpdatePads in game state %d", state);
        lastState = state;
    }
    if (DriveSaveStart(g_updatePads)) {
        return;
    }
    game::SkipToNewGame();
    g_updatePads();
    if (g_listSource == kAnimations) {
        DriveAnimationTestPad();
    } else if (g_listSource == kPoses) {
        DrivePoseTestPad();
    }
}

void __cdecl GameProcessHook() {
    if (TestMessageDispatchActive()) {
        return;
    }
    if (!SaveStartReady()) {
        g_gameProcess();
        return;
    }
    if (!g_done && g_cutsceneTest) {
        if (RunCutsceneTestFrame()) {
            g_done = true;
            core::Log("autotest: finished");
            game::RequestQuit();
        }
    } else if (!g_done && g_listSource != kAnimations && g_listSource != kPerf &&
               g_listSource != kPoses) {
        RunAll();
    } else if (g_reloading) {
        if (RunReloadPassFrame()) {
            g_reloading = false;
            Finish();
        }
    } else if (!g_done && (g_listSource == kPerf ? RunPerfTestFrame() :
                          g_listSource == kPoses ? RunPoseTestFrame() : RunAnimationTestFrame())) {
        g_done = true;
        core::Log("autotest: finished");
        game::RequestQuit();
    } else if (g_stayEnd != 0) {
        Stay();
    }
    if (!TestQuitRequested()) {
        g_gameProcess();
    }
}

}  // namespace

bool CreateAutotestHooks() {
    g_listSource = ReadVariable();
    if (g_listSource.empty()) {
        return false;
    }
    core::Log("autotest: %ls=%s", kVariable, core::Narrow(g_listSource).c_str());
    if (!game::VerifyAutotestSites() || !PrepareSaveStart()) {
        core::Log("autotest: unexpected code, not started");
        return false;
    }
    // The hooks go live from this thread while the game starts up; a later
    // state only means the movies or the menu may already have begun, which
    // SkipToNewGame still ends.
    core::Log("autotest: game state %d when the hooks were created", game::GameState());
    if (g_listSource == kAnimations) {
        StartAnimationTest();
    }
    if (g_listSource == kPoses && !StartPoseTest()) {
        core::Log("autotest: the pose test cannot start");
        return false;
    }
    if (g_listSource != kPerf) {
        streaming::DisableBackgroundBuild();
    }
    core::Log("autotest: background build %s",
              g_listSource == kPerf ? "enabled" : "disabled");
    if (g_listSource == kPerf && !StartPerfTest()) {
        core::Log("autotest: the performance test cannot start");
        return false;
    }
    const std::wstring cutscenePrefix(std::begin(kCutsceneTestPrefix),
                                      std::end(kCutsceneTestPrefix) - 1);
    if (g_listSource.compare(0, cutscenePrefix.size(), cutscenePrefix) == 0) {
        g_cutsceneTest = StartCutsceneTest(g_listSource.substr(cutscenePrefix.size()));
        if (!g_cutsceneTest) {
            core::Log("autotest: cutscene test not started");
            return false;
        }
    }
    AddVectoredExceptionHandler(0, LogAccessViolation);
    // Other plugins in the target setup detour CPad::UpdatePads too; the
    // autotest chains through theirs.
    if (!core::CreateHook(game::kUpdatePads, reinterpret_cast<void*>(&UpdatePadsHook),
                          reinterpret_cast<void**>(&g_updatePads), true)) {
        return false;
    }
    if (!core::CreateHook(game::kGameProcess, reinterpret_cast<void*>(&GameProcessHook),
                          reinterpret_cast<void**>(&g_gameProcess))) {
        core::RemoveHook(game::kUpdatePads);
        return false;
    }
    StartWatchdog();
    return true;
}

}  // namespace autotest
