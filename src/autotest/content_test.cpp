#include "autotest/content_test.h"
#include "autotest/content_scene.h"

#include "autotest/new_object_test.h"
#include "autotest/new_upgrade_test.h"
#include "autotest/new_vehicle_test.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/module.h"
#include "core/patch.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/debug_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "game/test_addresses.h"
#include "registry/content_scan.h"
#include "vfs/stream_reader.h"

#include <windows.h>

#include <cstdint>
#include <string>

namespace autotest {
namespace {

constexpr wchar_t kVariable[] = L"RESOURCESYSTEM_CONTENT_TEST";
// The new vehicles of the test mod (autotest/new_vehicle_test.h).
constexpr const char* kTestVehicles[] = {"vehicles/testcop", "vehicles/testboat",
                                         "vehicles/testplane"};
// Slot 8 of the save menu (GTASAsf8.b).
constexpr int32_t kSaveSlot = 7;
constexpr int32_t kGameStateFrontendIdle = 7;
constexpr int32_t kGameStatePlaying = 9;
// Frames of play before each step, so the world around the player streams in.
constexpr int32_t kModTestFrame = 80;
constexpr int32_t kSpawnFrame = 90;
constexpr int32_t kSaveFrame = 150;
constexpr uint16_t kAlwaysGenerate = 0xFFFF;
// Metres between the car generators of the test vehicles.
constexpr float kGeneratorSpacing = 12.0f;

struct Vector {
    float x, y, z;
};

using GameFunction = void(__cdecl*)();
using CreateCarGeneratorFunction = int32_t(__cdecl*)(Vector, float, int32_t, int32_t, int32_t,
                                                     int32_t, int32_t, int32_t, int32_t, int32_t,
                                                     int32_t, int32_t);
using FindPlayerCoorsFunction = Vector*(__cdecl*)(Vector*, int32_t);
using SlotFunction = bool(__cdecl*)(int32_t);
using SaveSlotFunction = uint32_t(__thiscall*)(void*, int32_t);
using MenuFunction = void(__thiscall*)(void*);

enum class Mode { kSave, kLoad };

Mode g_mode = Mode::kSave;
GameFunction g_updatePads = nullptr;
GameFunction g_gameProcess = nullptr;
bool g_loadRequested = false;
int32_t g_seedSlot = -1;
bool g_newVehicleTest = false;
bool g_newObjectTest = false;
bool g_newUpgradeTest = false;
bool g_modTestsDone = false;
bool g_finished = false;
int32_t g_frame = 0;

int32_t AssetId(const char* path) {
    const registry::Content* content = registry::ActiveContent();
    const registry::Asset* asset = content ? content->assets.FindByPath(path) : nullptr;
    return asset ? asset->Id() : -1;
}

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

void CreateGenerator(const char* path, float offset) {
    Vector position = {};
    reinterpret_cast<FindPlayerCoorsFunction>(game::kFindPlayerCoors.address)(&position, -1);
    position.y += 8.0f + offset;
    const int32_t id = AssetId(path);
    const int32_t index = reinterpret_cast<CreateCarGeneratorFunction>(
        game::kCreateCarGenerator.address)(position, 0.0f, id, -1, -1, 1, 0, 0, 0, 0, 0, 1);
    if (index >= 0) {
        At<uint16_t>(game::kCarGenerators + index * game::kCarGeneratorSize +
                     game::kCarGeneratorGenerateCount) = kAlwaysGenerate;
    }
    core::Log("content test: car generator %d for model %d at %.1f %.1f %.1f", index, id,
              position.x, position.y, position.z);
}

void Save() {
    const uint32_t result = reinterpret_cast<SaveSlotFunction>(game::kSaveSlot.address)(
        reinterpret_cast<void*>(game::kPcSaveHelper), kSaveSlot);
    core::Log("content test: save to slot %d %s", kSaveSlot + 1, result == 0 ? "done" : "FAILED");
}

void CheckGenerators(const char* path) {
    const int32_t id = AssetId(path);
    int found = 0;
    for (size_t i = 0; i < game::kCarGeneratorCount; ++i) {
        const uintptr_t generator = game::kCarGenerators + i * game::kCarGeneratorSize;
        if (At<bool>(generator + game::kCarGeneratorUsed) && At<int16_t>(generator) == id) {
            ++found;
            core::Log("content test: loaded car generator %u has model %d",
                      static_cast<unsigned>(i), id);
        }
    }
    core::Log("content test: %d car generators with the new model %d after loading", found, id);
}

void CountVehicles() {
    struct Pool {
        uint8_t* objects;
        uint8_t* byteMap;
        int32_t size;
    };
    const Pool* pool = At<Pool*>(game::kVehiclePool);
    for (const char* path : kTestVehicles) {
        const int32_t id = AssetId(path);
        int count = 0;
        for (int32_t i = 0; pool && i < pool->size; ++i) {
            const uint8_t* vehicle = pool->objects + i * game::kVehiclePoolElementSize;
            count += (pool->byteMap[i] & 0x80) == 0 &&
                             *reinterpret_cast<const int16_t*>(vehicle +
                                                               game::kEntityModelIndex) == id
                         ? 1
                         : 0;
        }
        core::Log("content test: %d vehicles of %s (model %d) in the world", count, path, id);
    }
}

void CreateGenerators() {
    float offset = 0.0f;
    for (const char* path : kTestVehicles) {
        CreateGenerator(path, offset);
        offset += kGeneratorSpacing;
    }
}

void Finish() {
    g_finished = true;
    CountVehicles();
    vfs::LogReadStatistics();
    core::Log("autotest: finished");
    game::RequestQuit();
}

// The save pass checks collision and stores upgrades before creating the
// generators. The load pass also checks landing and restores garage upgrades.
bool RunModTests() {
    const bool save = g_mode == Mode::kSave;
    return (!g_newObjectTest || RunNewObjectTest(save)) &&
           (!g_newUpgradeTest || RunNewUpgradeTest(save));
}

void Step() {
    if (g_mode == Mode::kLoad && !g_modTestsDone) {
        g_modTestsDone = RunModTests();
        return;
    }
    if (g_mode == Mode::kSave && g_frame == kModTestFrame && !g_modTestsDone) {
        g_modTestsDone = RunModTests();
        if (!g_modTestsDone) {
            return;
        }
    }
    ++g_frame;
    if (g_mode == Mode::kSave && g_frame == kModTestFrame) {
        g_modTestsDone = RunModTests();
        if (!g_modTestsDone) {
            return;
        }
    }
    if (g_frame == 1) {
        core::Log("content test: in game, mode %s", g_mode == Mode::kSave ? "save" : "load");
        for (const char* path : kTestVehicles) {
            if (g_mode == Mode::kLoad) {
                CheckGenerators(path);
            }
        }
    } else if (g_frame == kSpawnFrame) {
        vfs::LogReadStatistics();
    }
    const bool tested =
        !g_newVehicleTest || (g_frame >= kSpawnFrame && RunNewVehicleTest(g_frame));
    if (g_frame == kSaveFrame) {
        CountVehicles();
        if (g_mode == Mode::kSave) {
            CreateGenerators();
            Save();
        }
    } else if (g_frame > kSaveFrame && tested && !g_finished) {
        Finish();
    }
}

void RequestLoad() {
    g_loadRequested = true;
    const int32_t slot = g_mode == Mode::kLoad ? kSaveSlot : g_seedSlot;
    if (!reinterpret_cast<SlotFunction>(game::kCheckSlotDataValid.address)(slot)) {
        core::Log("content test: required slot %d holds no valid save; test aborted", slot + 1);
        game::RequestQuit();
        return;
    }
    reinterpret_cast<MenuFunction>(game::kDoSettingsBeforeStartingAGame.address)(
        reinterpret_cast<void*>(game::kFrontEndMenuManager));
    At<bool>(game::kMenuDontDrawFrontEnd) = true;
    At<bool>(game::kMenuLoadingData) = true;
    core::Log("content test: loading slot %d", slot + 1);
}

// Logs the address of an access violation and the code addresses on the
// stack, so a crash during the test can be located with the PDB.
LONG CALLBACK LogAccessViolation(EXCEPTION_POINTERS* exception) {
    constexpr size_t kStackWords = 192;
    const EXCEPTION_RECORD& record = *exception->ExceptionRecord;
    if (record.ExceptionCode != EXCEPTION_ACCESS_VIOLATION) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const auto plugin = reinterpret_cast<uintptr_t>(core::SelfModule());
    HMODULE module = nullptr;
    wchar_t name[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCWSTR>(record.ExceptionAddress), &module)) {
        GetModuleFileNameW(module, name, MAX_PATH);
    }
    core::Log("content test: access violation at 0x%08X in %ls (plugin base 0x%08X) on 0x%08X",
              static_cast<unsigned>(reinterpret_cast<uintptr_t>(record.ExceptionAddress)), name,
              static_cast<unsigned>(plugin),
              static_cast<unsigned>(record.ExceptionInformation[1]));
    const auto* stack = reinterpret_cast<const uintptr_t*>(exception->ContextRecord->Esp);
    for (size_t i = 0; i < kStackWords && core::IsReadable(reinterpret_cast<uintptr_t>(stack + i),
                                                          sizeof(uintptr_t)); ++i) {
        const uintptr_t value = stack[i];
        const bool game = value >= 0x401000 && value < 0x1600000;
        const bool own = value >= plugin && value < plugin + 0x400000;
        if (game || own) {
            core::Log("content test:   stack 0x%08X", static_cast<unsigned>(value));
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void __cdecl UpdatePadsHook() {
    if ((g_mode == Mode::kLoad || g_seedSlot >= 0) && !g_loadRequested &&
        game::GameState() == kGameStateFrontendIdle) {
        // Let the frontend process at least once and initialise its state.
        // Loading before the menu opens bypasses that initialisation.
        g_updatePads();
        if (game::LoadMenuReady()) {
            RequestLoad();
        }
        return;
    }
    game::SkipToNewGame();
    g_updatePads();
    if (g_newVehicleTest) {
        DriveNewVehiclePad();
    }
}

void __cdecl GameProcessHook() {
    if (game::GameState() == kGameStatePlaying && ContentSceneReady()) {
        Step();
    }
    g_gameProcess();
}

}  // namespace

bool CreateContentTestHooks() {
    wchar_t value[16] = {};
    const DWORD length = GetEnvironmentVariableW(kVariable, value, 16);
    if (length == 0 || length >= 16) {
        return false;
    }
    g_mode = std::wstring(value) == L"load" ? Mode::kLoad : Mode::kSave;
    wchar_t seed[4] = {};
    const DWORD seedLength = GetEnvironmentVariableW(L"RESOURCESYSTEM_CONTENT_SEED_SLOT", seed, 4);
    if (seedLength) {
        if (seedLength != 1 || seed[0] < L'1' || seed[0] > L'7') {
            core::Log("content test: seed slot must be 1-7; slot 8 is the test destination");
            return false;
        }
        g_seedSlot = seed[0] - L'1';
    }
    for (const core::PatternSite* site :
         {&game::kVehicleCheat, &game::kCreateCarGenerator, &game::kFindPlayerCoors,
          &game::kCheckSlotDataValid, &game::kSaveSlot, &game::kDoSettingsBeforeStartingAGame}) {
        if (!core::VerifyPattern(*site)) {
            core::Log("content test: unexpected code, not started");
            return false;
        }
    }
    if (!PrepareContentScene() || !game::VerifyAutotestSites() ||
        !core::CreateHook(game::kUpdatePads, reinterpret_cast<void*>(&UpdatePadsHook),
                          reinterpret_cast<void**>(&g_updatePads))) {
        return false;
    }
    if (!core::CreateHook(game::kGameProcess, reinterpret_cast<void*>(&GameProcessHook),
                          reinterpret_cast<void**>(&g_gameProcess))) {
        core::RemoveHook(game::kUpdatePads);
        return false;
    }
    g_newVehicleTest = PrepareNewVehicleTest();
    g_newObjectTest = PrepareNewObjectTest();
    g_newUpgradeTest = PrepareNewUpgradeTest();
    AddVectoredExceptionHandler(0, LogAccessViolation);
    core::Log("content test: mode %ls", value);
    return true;
}

}  // namespace autotest
