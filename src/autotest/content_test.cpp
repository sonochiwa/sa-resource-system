#include "autotest/content_test.h"

#include "core/hook.h"
#include "core/log.h"
#include "core/module.h"
#include "core/patch.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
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
// The vanilla vehicle that mods\test-replace replaces and the new vehicle of
// mods\test-newcar. The cheat spawner clears the spot it uses, so the vehicle
// spawned last is the one that stays.
constexpr const char* kTestVehicles[] = {"vehicles/banshee", "vehicles/testcar"};
constexpr const char* kNewVehicle = "vehicles/testcar";
// Slot 8 of the save menu (GTASAsf8.b).
constexpr int32_t kSaveSlot = 7;
constexpr int32_t kGameStateFrontendIdle = 7;
constexpr int32_t kGameStatePlaying = 9;
// Frames of play before each step, so the world around the player streams in.
constexpr int32_t kSpawnFrame = 90;
constexpr int32_t kSaveFrame = 150;
constexpr int32_t kQuitFrame = 210;
constexpr uint16_t kAlwaysGenerate = 0xFFFF;

struct Vector {
    float x, y, z;
};

using GameFunction = void(__cdecl*)();
using VehicleCheatFunction = uint8_t*(__cdecl*)(int32_t);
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

void SpawnVehicles() {
    for (const char* path : kTestVehicles) {
        const int32_t id = AssetId(path);
        const auto spawn = reinterpret_cast<VehicleCheatFunction>(game::kVehicleCheat.address);
        uint8_t* vehicle = id >= 0 ? spawn(id) : nullptr;
        const int16_t model = vehicle ? *reinterpret_cast<int16_t*>(vehicle +
                                                                     game::kEntityModelIndex)
                                      : -1;
        core::Log("content test: spawn %s (model %d): %s, vehicle model %d, model info %p",
                  path, id, vehicle ? "created" : "FAILED", model, game::ModelInfo(id));
    }
}

void CreateGenerator() {
    Vector position = {};
    reinterpret_cast<FindPlayerCoorsFunction>(game::kFindPlayerCoors.address)(&position, -1);
    position.y += 8.0f;
    const int32_t id = AssetId(kNewVehicle);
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

void CheckGenerators() {
    const int32_t id = AssetId(kNewVehicle);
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

void Step() {
    ++g_frame;
    if (g_frame == 1) {
        core::Log("content test: in game, mode %s", g_mode == Mode::kSave ? "save" : "load");
        if (g_mode == Mode::kLoad) {
            CheckGenerators();
        }
    } else if (g_frame == kSpawnFrame) {
        vfs::LogReadStatistics();
        SpawnVehicles();
    } else if (g_frame == kSaveFrame) {
        CountVehicles();
        if (g_mode == Mode::kSave) {
            CreateGenerator();
            Save();
        }
    } else if (g_frame == kQuitFrame) {
        CountVehicles();
        vfs::LogReadStatistics();
        core::Log("autotest: finished");
        game::RequestQuit();
    }
}

void RequestLoad() {
    g_loadRequested = true;
    if (!reinterpret_cast<SlotFunction>(game::kCheckSlotDataValid.address)(kSaveSlot)) {
        core::Log("content test: slot %d holds no valid save; starting a new game", kSaveSlot + 1);
        return;
    }
    reinterpret_cast<MenuFunction>(game::kDoSettingsBeforeStartingAGame.address)(
        reinterpret_cast<void*>(game::kFrontEndMenuManager));
    At<bool>(game::kMenuDontDrawFrontEnd) = true;
    At<bool>(game::kMenuLoadingData) = true;
    core::Log("content test: loading slot %d", kSaveSlot + 1);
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
    if (g_mode == Mode::kLoad && !g_loadRequested && game::GameState() == kGameStateFrontendIdle) {
        RequestLoad();
    }
    game::SkipToNewGame();
    g_updatePads();
}

void __cdecl GameProcessHook() {
    if (game::GameState() == kGameStatePlaying) {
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
    for (const core::PatternSite* site :
         {&game::kVehicleCheat, &game::kCreateCarGenerator, &game::kFindPlayerCoors,
          &game::kCheckSlotDataValid, &game::kSaveSlot, &game::kDoSettingsBeforeStartingAGame}) {
        if (!core::VerifyPattern(*site)) {
            core::Log("content test: unexpected code, not started");
            return false;
        }
    }
    if (!game::VerifyAutotestSites() ||
        !core::CreateHook(game::kUpdatePads, reinterpret_cast<void*>(&UpdatePadsHook),
                          reinterpret_cast<void**>(&g_updatePads))) {
        return false;
    }
    if (!core::CreateHook(game::kGameProcess, reinterpret_cast<void*>(&GameProcessHook),
                          reinterpret_cast<void**>(&g_gameProcess))) {
        core::RemoveHook(game::kUpdatePads);
        return false;
    }
    AddVectoredExceptionHandler(0, LogAccessViolation);
    core::Log("content test: mode %ls", value);
    return true;
}

}  // namespace autotest
