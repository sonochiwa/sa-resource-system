#include "autotest/audit_tour.h"

#include "autotest/audit_car.h"
#include "autotest/audit_state.h"
#include "autotest/clothes_test.h"
#include "autotest/content_scene.h"
#include "autotest/file_audit.h"
#include "autotest/save_start.h"
#include "core/call_redirect.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/audit_addresses.h"
#include "game/cutscene_addresses.h"
#include "game/debug_addresses.h"
#include "game/frontend.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "game/vehicle_test_addresses.h"

#include <windows.h>

#include <cstdint>
#include <iterator>
#include <string>

namespace autotest {
namespace {

constexpr wchar_t kVariable[] = L"RESOURCESYSTEM_FILE_AUDIT";

struct Vector {
    float x, y, z;
};

struct Place {
    const char* name;
    float x, y;
};

// Places in every part of the map, so the tour streams the models, texture
// dictionaries, collision, IPLs, paths and animations of each region.
constexpr Place kPlaces[] = {
    {"grove street", 2495.0f, -1670.0f}, {"downtown los santos", 1480.0f, -1740.0f},
    {"santa maria beach", 410.0f, -1800.0f}, {"los santos airport", 1700.0f, -2450.0f},
    {"angel pine", -2150.0f, -2400.0f},     {"doherty", -2030.0f, 150.0f},
    {"san fierro downtown", -1899.125f, 818.375f}, {"fort carson", -150.0f, 1100.0f},
    {"the strip", 2040.0f, 1500.0f},        {"palomino creek", 2300.0f, 60.0f},
};
constexpr size_t kLoadPlaces = 3;

// Binco in Ganton: interior 15.
constexpr Vector kClothesShop = {207.7f, -109.0f, 1005.1f};
constexpr uint8_t kClothesShopArea = 15;

// Cutscenes from every part of the story: definitions, animations, camera
// paths and the models they load by name.
constexpr const char* kCutscenes[] = {"intro1a", "sweet1a", "ryder1a", "cas_1a", "desert1"};
constexpr DWORD kCutsceneMs = 8000;
constexpr DWORD kCutsceneLoadMs = 60000;

// A Sultan: four doors, common in traffic, drives well on any road.
constexpr int32_t kCarModel = 560;
constexpr DWORD kSettleMs = 5000;
constexpr DWORD kWalkMs = 10000;
constexpr DWORD kDriveMs = 20000;
constexpr DWORD kReportMs = 5000;
constexpr float kAboveGround = 1.0f;
constexpr float kCarAboveGround = 2.0f;
constexpr int16_t kStickForward = -128;
constexpr int16_t kStickTurn = 40;
constexpr int16_t kButtonDown = 255;
constexpr int32_t kSaveSlot = 7;
constexpr int32_t kGameStateFrontendIdle = 7;
constexpr int32_t kGameStatePlaying = 9;

enum class Mode { kTour, kLoad };
enum class Step { kStart, kSettle, kWalk, kClothes, kCutscenes, kDrive, kDone };

using GameFunction = void(__cdecl*)();
using ScriptFunction = void(__thiscall*)(void*);
using VehicleCheatFunction = uint8_t*(__cdecl*)(int32_t);
using PlayerPedFunction = uint8_t*(__cdecl*)(int32_t);
using TeleportFunction = void(__thiscall*)(void*, Vector, bool);
using LoadSceneFunction = void(__cdecl*)(const Vector*);
using GroundFunction = float(__cdecl*)(Vector, bool*, void**);
using FadeFunction = void(__thiscall*)(void*, float, uint16_t);
using CameraFunction = void(__thiscall*)(void*);
using SlotFunction = bool(__cdecl*)(int32_t);
using SaveSlotFunction = uint32_t(__thiscall*)(void*, int32_t);
using MenuFunction = void(__thiscall*)(void*);
using NameFunction = void(__cdecl*)(const char*);

Mode g_mode = Mode::kTour;
Step g_step = Step::kStart;
GameFunction g_updatePads = nullptr;
GameFunction g_gameProcess = nullptr;
ScriptFunction g_scriptsProcess = nullptr;
bool g_loadRequested = false;
DWORD g_stepStart = 0;
DWORD g_lastReport = 0;
size_t g_place = 0;
bool g_placeStarted = false;
uint8_t* g_car = nullptr;
// The cutscene being loaded or played, and whether it plays.
size_t g_cutscene = 0;
bool g_cutscenePlaying = false;
bool g_routeOk = true;

void Finish();

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

template <typename T>
T Function(const core::PatternSite& site) {
    return reinterpret_cast<T>(site.address);
}

size_t PlaceCount() {
    return g_mode == Mode::kLoad ? kLoadPlaces : std::size(kPlaces);
}

uint8_t* Player() {
    return Function<PlayerPedFunction>(game::kFindPlayerPed)(-1);
}

void Teleport(void* entity, const Vector& position) {
    const auto* vtable = Field<const uintptr_t*>(entity, 0);
    reinterpret_cast<TeleportFunction>(vtable[game::kEntityTeleportSlot])(entity, position,
                                                                          true);
}

void SetArea(uint8_t area) {
    At<int32_t>(game::kCurrentArea) = area;
    Field<uint8_t>(Player(), game::kEntityAreaCode) = area;
    if (g_car) {
        Field<uint8_t>(g_car, game::kEntityAreaCode) = area;
    }
}

void ShowPlayer() {
    void* camera = reinterpret_cast<void*>(game::kTheCamera);
    Function<CameraFunction>(game::kCameraBehindPlayer)(camera);
    Function<FadeFunction>(game::kCameraFade)(camera, 0.1f, game::kFadeToGame);
}

// Loads everything around the place, then puts the entity there.
void MoveTo(void* entity, const Vector& position) {
    Function<LoadSceneFunction>(game::kLoadScene)(&position);
    Teleport(entity, position);
    ShowPlayer();
}

// The ground is known only once the scene's collision has loaded.
bool Ground(const Place& place, float above, Vector& position) {
    const Vector around = {place.x, place.y, 0.0f};
    Function<LoadSceneFunction>(game::kLoadSceneCollision)(&around);
    Function<LoadSceneFunction>(game::kLoadScene)(&around);
    bool found = false;
    const float z = Function<GroundFunction>(game::kFindGround3D)(
        {place.x, place.y, 1000.0f}, &found, nullptr);
    if (!found) {
        core::Log("audit tour: no ground at %s", place.name);
        g_routeOk = false;
        return false;
    }
    core::Log("audit tour: ground at %s %.3f", place.name, z);
    position = {place.x, place.y, z + above};
    return true;
}

void StartStep(Step step, const char* phase) {
    g_step = step;
    g_stepStart = GetTickCount();
    g_place = 0;
    g_placeStarted = false;
    SetAuditPhase(phase);
}

void Save() {
    const uint32_t result = reinterpret_cast<SaveSlotFunction>(game::kSaveSlot.address)(
        reinterpret_cast<void*>(game::kPcSaveHelper), kSaveSlot);
    core::Log("audit tour: save to slot %d %s", kSaveSlot + 1, result == 0 ? "done" : "FAILED");
    g_routeOk = result == 0 && g_routeOk;
}

// Visits the places one after another, each for duration; returns true when
// the last one is done.
bool Visit(DWORD duration, bool driving) {
    const DWORD now = GetTickCount();
    if (!g_placeStarted) {
        const Place& place = kPlaces[g_place];
        void* entity = driving ? static_cast<void*>(g_car) : static_cast<void*>(Player());
        Vector position = {};
        if (!Ground(place, driving ? kCarAboveGround : kAboveGround, position)) {
            Finish();
            return false;
        }
        if (driving && !RepairAuditCar(g_car)) {
            g_routeOk = false;
            Finish();
            return false;
        }
        MoveTo(entity, position);
        core::Log("audit tour: %s at %s", driving ? "driving" : "walking", place.name);
        g_placeStarted = true;
        g_stepStart = now;
        g_lastReport = now - kReportMs;
        return false;
    }
    if (driving && !KeepAuditCarDriving(g_car, Player())) {
        g_routeOk = false;
        Finish();
        return false;
    }
    if (now - g_lastReport >= kReportMs) {
        g_lastReport = now;
        const Vector* position = reinterpret_cast<const Vector*>(
            Field<uint8_t*>(driving ? static_cast<void*>(g_car) : static_cast<void*>(Player()),
                            game::kPlaceableMatrix) +
            game::kMatrixPosition);
        core::Log("audit tour:   at %.0f %.0f %.0f", position->x, position->y, position->z);
        LogAuditPlayer();
        if (driving) {
            const Vector& speed = Field<Vector>(g_car, game::kPhysicalMoveSpeed);
            core::Log("audit tour:   car %u speed %.5g %.5g %.5g timestep %.5g",
                      Field<uint16_t>(g_car, game::kEntityModelIndex), speed.x, speed.y,
                      speed.z, At<float>(game::kAuditTimeStep));
        }
        const Place& place = kPlaces[g_place];
        if (!AuditPositionValid(position->x, position->y, position->z, place.x, place.y, driving)) {
            core::Log("audit tour: position outside the route bounds");
            g_routeOk = false;
            Finish();
            return false;
        }
    }
    if (now - g_stepStart < duration) {
        return false;
    }
    g_placeStarted = false;
    return ++g_place >= PlaceCount();
}

void StartDriving() {
    SetArea(0);
    g_car = Function<VehicleCheatFunction>(game::kVehicleCheat)(kCarModel);
    if (!g_car) {
        core::Log("audit tour: no car could be spawned; the drive is skipped");
        g_routeOk = false;
        StartStep(Step::kDone, "finish");
        return;
    }
    Field<uint8_t>(g_car, game::kVehicleCreatedBy) = game::kMissionVehicle;
    if (!KeepAuditCarDriving(g_car, Player())) {
        g_routeOk = false;
        Finish();
        return;
    }
    StartStep(Step::kDrive, "driving");
}

void VisitClothesShop() {
    StartStep(Step::kClothes, "clothes shop");
    SetArea(kClothesShopArea);
    MoveTo(Player(), kClothesShop);
    core::Log("audit tour: in the clothes shop (interior %u)",
              static_cast<unsigned>(kClothesShopArea));
    const bool dressed = RunClothesTest();
    core::Log("audit tour: outfits %s", dressed ? "done" : "FAILED");
    g_routeOk = dressed && g_routeOk;
}

void StartCutscene(DWORD now) {
    SetArea(0);
    core::Log("audit tour: cutscene %s loading", kCutscenes[g_cutscene]);
    reinterpret_cast<NameFunction>(game::kLoadCutsceneData.address)(kCutscenes[g_cutscene]);
    g_cutscenePlaying = false;
    g_stepStart = now;
}

// Loads and plays the cutscenes one after another; returns true when the
// last one is done.
bool PlayCutscenes(DWORD now) {
    if (!g_cutscenePlaying) {
        const bool loaded = At<int32_t>(game::kCutsceneLoadStatus) == game::kCutsceneLoaded;
        if (!loaded && now - g_stepStart < kCutsceneLoadMs) {
            return false;
        }
        if (loaded) {
            reinterpret_cast<GameFunction>(game::kStartCutscene.address)();
            g_cutscenePlaying = true;
            g_stepStart = now;
            core::Log("audit tour: cutscene %s playing", kCutscenes[g_cutscene]);
            return false;
        }
        core::Log("audit tour: cutscene %s NOT LOADED", kCutscenes[g_cutscene]);
        g_routeOk = false;
    } else if (now - g_stepStart < kCutsceneMs) {
        return false;
    }
    reinterpret_cast<GameFunction>(game::kDeleteCutsceneData.address)();
    if (++g_cutscene >= std::size(kCutscenes)) {
        return true;
    }
    StartCutscene(now);
    return false;
}

void Finish() {
    g_step = Step::kDone;
    SetAuditPhase("finish");
    FinishFileAudit();
    core::Log("audit tour: route %s", g_routeOk ? "PASS" : "FAIL");
    core::Log("autotest: finished");
    game::RequestQuit();
}

void Advance() {
    if (g_step != Step::kStart && !AuditPlayerValid()) {
        g_routeOk = false;
        Finish();
        return;
    }
    const DWORD now = GetTickCount();
    switch (g_step) {
    case Step::kStart:
        if (!ContentSceneReady()) {
            return;
        }
        if (!BeginAuditState()) {
            g_routeOk = false;
            Finish();
            return;
        }
        core::Log("audit tour: in game, mode %s", g_mode == Mode::kTour ? "tour" : "load");
        StartStep(Step::kSettle, g_mode == Mode::kTour ? "tour start" : "load");
        ShowPlayer();
        break;
    case Step::kSettle:
        if (now - g_stepStart >= kSettleMs) {
            if (g_mode == Mode::kTour) {
                SetAuditPhase("save");
                Save();
            }
            StartStep(Step::kWalk, "walking");
        }
        break;
    case Step::kWalk:
        if (Visit(kWalkMs, false)) {
            if (g_mode == Mode::kTour) {
                VisitClothesShop();
            } else {
                StartDriving();
            }
        }
        break;
    case Step::kClothes:
        StartStep(Step::kCutscenes, "cutscenes");
        StartCutscene(now);
        break;
    case Step::kCutscenes:
        if (PlayCutscenes(now)) {
            Vector position = {};
            if (!Ground(kPlaces[0], kAboveGround, position)) {
                Finish();
                break;
            }
            MoveTo(Player(), position);
            StartDriving();
        }
        break;
    case Step::kDrive:
        if (Visit(kDriveMs, true)) {
            Finish();
        }
        break;
    case Step::kDone:
        break;
    }
}

void DrivePad() {
    const uintptr_t pad = game::kPlayerPad;
    const DWORD phase = (GetTickCount() / 2000) % 4;
    const int16_t turn = phase == 1 ? kStickTurn : phase == 3 ? -kStickTurn : 0;
    if (g_step == Step::kWalk && g_placeStarted) {
        At<int16_t>(pad + game::kPadLeftStickX) = turn;
        At<int16_t>(pad + game::kPadLeftStickY) = kStickForward;
        At<int16_t>(pad + game::kPadButtonCross) = kButtonDown;
    } else if (g_step == Step::kDrive && g_placeStarted) {
        At<int16_t>(pad + game::kPadLeftStickX) = turn;
        At<int16_t>(pad + game::kPadButtonCross) = AuditCarNeedsThrottle(g_car) ? kButtonDown : 0;
    }
}

void RequestLoad() {
    g_loadRequested = true;
    if (!reinterpret_cast<SlotFunction>(game::kCheckSlotDataValid.address)(kSaveSlot)) {
        core::Log("audit tour: slot %d holds no valid save; load aborted", kSaveSlot + 1);
        game::RequestQuit();
        return;
    }
    reinterpret_cast<MenuFunction>(game::kDoSettingsBeforeStartingAGame.address)(
        reinterpret_cast<void*>(game::kFrontEndMenuManager));
    At<bool>(game::kMenuDontDrawFrontEnd) = true;
    At<bool>(game::kMenuLoadingData) = true;
    core::Log("audit tour: loading slot %d", kSaveSlot + 1);
}

void __cdecl UpdatePadsHook() {
    if (g_mode == Mode::kTour && DriveSaveStart(g_updatePads)) {
        return;
    }
    if (g_mode == Mode::kLoad && !g_loadRequested && game::GameState() == kGameStateFrontendIdle) {
        g_updatePads();
        if (game::LoadMenuReady()) {
            RequestLoad();
        }
        return;
    }
    game::SkipToNewGame();
    g_updatePads();
    DrivePad();
}

void __cdecl GameProcessHook() {
    if (game::GameState() == kGameStatePlaying && g_step != Step::kDone) {
        Advance();
    }
    g_gameProcess();
}

// Allow initialization to create the player; hold script threads during the tour.
void __fastcall ScriptsProcessHook(void* script, void*) {
    if (g_step == Step::kStart) {
        g_scriptsProcess(script);
    }
}

}  // namespace

bool CreateAuditTourHooks() {
    wchar_t value[16] = {};
    const DWORD length = GetEnvironmentVariableW(kVariable, value, 16);
    const std::wstring mode = length > 0 && length < 16 ? value : L"";
    if (mode != L"tour" && mode != L"load") {
        return false;
    }
    g_mode = mode == L"load" ? Mode::kLoad : Mode::kTour;
    for (const core::PatternSite* site :
         {&game::kVehicleCheat, &game::kFindPlayerPed, &game::kSetPedInCarDirect,
          &game::kAuditFixCar, &game::kLoadScene, &game::kLoadSceneCollision,
          &game::kFindGround3D, &game::kCameraFade,
          &game::kCameraBehindPlayer, &game::kCheckSlotDataValid, &game::kSaveSlot,
          &game::kDoSettingsBeforeStartingAGame}) {
        if (!core::VerifyPattern(*site)) {
            core::Log("audit tour: unexpected code, not started");
            return false;
        }
    }
    for (const core::CodeSite* site :
         {&game::kLoadCutsceneData, &game::kStartCutscene, &game::kDeleteCutsceneData}) {
        if (!core::VerifySite(*site)) {
            core::Log("audit tour: unexpected code, not started");
            return false;
        }
    }
    if (!PrepareSaveStart() || !PrepareContentScene() || !PrepareAuditState() ||
        !game::VerifyAutotestSites() ||
        !core::CreateHook(game::kUpdatePads, reinterpret_cast<void*>(&UpdatePadsHook),
                          reinterpret_cast<void**>(&g_updatePads), true)) {
        return false;
    }
    if (!core::CreateHook(game::kGameProcess, reinterpret_cast<void*>(&GameProcessHook),
                          reinterpret_cast<void**>(&g_gameProcess))) {
        core::RemoveHook(game::kUpdatePads);
        return false;
    }
    if (!core::RedirectCall(game::kScriptsProcessCall,
                           reinterpret_cast<void*>(&ScriptsProcessHook),
                           reinterpret_cast<void**>(&g_scriptsProcess))) {
        core::RemoveHook(game::kGameProcess);
        core::RemoveHook(game::kUpdatePads);
        return false;
    }
    core::Log("audit tour: mode %ls", value);
    return true;
}

}  // namespace autotest
