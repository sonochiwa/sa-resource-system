#include "autotest/weapon_role_test.h"

#include "autotest/audit_state.h"
#include "autotest/jetpack_role_test.h"
#include "autotest/save_start.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/debug_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "game/pose_addresses.h"
#include "game/render_test_addresses.h"
#include "game/test_addresses.h"
#include "game/weapon_role_test_addresses.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>

namespace autotest {
namespace {

using GameFunction = void(__cdecl*)();
using FlashFunction = bool(__thiscall*)(void*, int32_t, bool);
using AlphaFunction = void(__thiscall*)(void*, bool);
GameFunction g_pads = nullptr;
GameFunction g_process = nullptr;
FlashFunction g_flash = nullptr;
AlphaFunction g_alpha = nullptr;
void* g_player = nullptr;
DWORD g_started = 0;
DWORD g_sampled = 0;
unsigned g_stage = 0;
unsigned g_samples = 0;
unsigned g_barrelMoved = 0;
unsigned g_flashes = 0;
unsigned g_visibleFlashes = 0;
unsigned g_idleFlashes = 0;
uint8_t g_maxAlpha = 0;
uint32_t g_ammoStart = 0;
uint32_t g_ammoLast = 0;
bool g_done = false;
game::RwFrame* g_barrel = nullptr;
game::RwMatrix g_previousBarrel = {};
constexpr int32_t kMinigunType = 38;
constexpr size_t kMinigunSlot = 7;

template <typename T>
const T& Field(const void* object, size_t offset) {
    return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(object) + offset);
}

void Finish(const char* reason) {
    if (g_done) {
        return;
    }
    g_done = true;
    core::Log("weapon roles: %s", reason);
    game::RequestQuit();
}

bool Minigun() {
    return g_player && !g_done && g_stage == 0 &&
        Field<int32_t>(g_player, game::kPosePedWeapons + kMinigunSlot * game::kPoseWeaponSize) ==
            kMinigunType;
}

uint8_t FlashAlpha() {
    auto* clump = Field<game::RpClump*>(g_player, game::kRoleWeaponClump);
    auto* frame = WeaponRoleFrame(clump, "gunflash");
    if (!frame) {
        return 0;
    }
    auto* link = frame->objectList.link.next;
    if (!link || link == &frame->objectList.link) {
        return 0;
    }
    const auto* atomic = reinterpret_cast<const game::RpAtomic*>(
        reinterpret_cast<const uint8_t*>(link) - offsetof(game::RpAtomic, inFrameList));
    if (atomic->object.type != 1 || (atomic->object.flags & 4) == 0 || !atomic->geometry) {
        return 0;
    }
    uint8_t alpha = 0;
    const auto& materials = atomic->geometry->matList;
    if (materials.numMaterials < 0 || materials.numMaterials > 64 || !materials.materials) {
        return 0;
    }
    for (int32_t i = 0; i < materials.numMaterials; ++i) {
        if (materials.materials[i]) {
            alpha = std::max(alpha, materials.materials[i]->color.alpha);
        }
    }
    return alpha;
}

bool __fastcall GunFlash(void* ped, void*, int32_t duration, bool left) {
    const bool result = g_flash(ped, duration, left);
    if (ped == g_player && Minigun() && result) {
        ++g_flashes;
    }
    return result;
}

void __fastcall GunFlashAlpha(void* ped, void*, bool hand) {
    g_alpha(ped, hand);
    if (ped == g_player && Minigun()) {
        const uint8_t alpha = FlashAlpha();
        g_maxAlpha = std::max(g_maxAlpha, alpha);
        g_visibleFlashes += alpha ? 1u : 0u;
        g_idleFlashes += alpha && GetTickCount() - g_started < 3000 ? 1u : 0u;
    }
}

bool Start() {
    g_player = reinterpret_cast<void*(__cdecl*)(int32_t)>(game::kFindPlayerPed.address)(-1);
    if (!g_player || !BeginAuditState()) {
        return false;
    }
    reinterpret_cast<void(__cdecl*)(uint8_t, uint8_t, uint8_t)>(
        game::kSetGameClock.address)(12, 0, 1);
    game::RequestModel(362, 0);
    game::LoadAllRequestedModels(false);
    using Give = int32_t(__thiscall*)(void*, int32_t, uint32_t, bool);
    using Select = void(__thiscall*)(void*, int32_t);
    if (reinterpret_cast<Give>(game::kRoleGiveWeapon.address)(g_player, kMinigunType, 2000, true) !=
        static_cast<int32_t>(kMinigunSlot)) {
        return false;
    }
    reinterpret_cast<Select>(game::kRoleSelectWeapon.address)(g_player, kMinigunType);
    g_ammoStart = g_ammoLast = Field<uint32_t>(g_player,
        game::kPosePedWeapons + kMinigunSlot * game::kPoseWeaponSize + game::kPoseWeaponAmmo);
    g_started = GetTickCount();
    core::Log("weapon roles: READY minigun ammo %u; native pad only after setup", g_ammoStart);
    return true;
}

bool SampleMinigun() {
    auto* clump = Field<game::RpClump*>(g_player, game::kRoleWeaponClump);
    auto* barrel = WeaponRoleFrame(clump, "minigun2");
    auto* flash = WeaponRoleFrame(clump, "gunflash");
    if (!barrel || !flash || (g_barrel && barrel != g_barrel)) {
        return false;
    }
    g_barrel = barrel;
    const float delta = WeaponRolePoseDelta(barrel->modelling, g_previousBarrel);
    if (!std::isfinite(delta)) {
        return false;
    }
    g_barrelMoved += g_samples && delta > 0.0001f ? 1u : 0u;
    g_previousBarrel = barrel->modelling;
    ++g_samples;
    g_ammoLast = Field<uint32_t>(g_player,
        game::kPosePedWeapons + kMinigunSlot * game::kPoseWeaponSize + game::kPoseWeaponAmmo);
    core::Log("weapon roles: minigun sample %u ammo %u barrel-delta %.6f flashes %u "
              "visible %u alpha %u", g_samples, g_ammoLast, delta,
              g_flashes, g_visibleFlashes, g_maxAlpha);
    return true;
}

void DrivePad() {
    auto* pad = reinterpret_cast<uint8_t*>(game::kPlayerPad);
    const DWORD elapsed = g_started ? GetTickCount() - g_started : 0;
    const bool firing = g_started && !g_done && g_stage == 0 &&
                        elapsed >= 3000 && elapsed < 13000;
    *reinterpret_cast<int16_t*>(pad + game::kPosePadAim) = firing ? 255 : 0;
    *reinterpret_cast<int16_t*>(pad + game::kPosePadFire) = firing ? 255 : 0;
    *reinterpret_cast<int16_t*>(pad + game::kPadLeftStickY) = 0;
    *reinterpret_cast<int16_t*>(pad + game::kRolePadThrust) = 0;
    if (g_stage == 1 && !g_done) {
        DriveJetpackRolePad();
    }
}

void __cdecl UpdatePads() {
    if (DriveSaveStart(g_pads)) {
        return;
    }
    if (!g_started) {
        game::SkipToNewGame();
    }
    g_pads();
    DrivePad();
}

void RunMinigun() {
    const DWORD now = GetTickCount();
    if (now - g_sampled >= 250) {
        g_sampled = now;
        if (!SampleMinigun()) {
            Finish("FAILED native barrel or muzzle frame observation");
            return;
        }
    }
    if (now - g_started < 18000) {
        return;
    }
    const bool pass = g_samples >= 40 && g_barrelMoved >= 10 && g_flashes >= 5 &&
                      g_visibleFlashes >= 5 && g_idleFlashes == 0 && g_ammoLast < g_ammoStart;
    core::Log("weapon roles: minigun %s samples %u moved %u flashes %u visible %u idle %u "
              "ammo %u -> %u max-alpha %u", pass ? "PASSED" : "FAILED", g_samples,
              g_barrelMoved, g_flashes, g_visibleFlashes, g_idleFlashes,
              g_ammoStart, g_ammoLast, g_maxAlpha);
    if (!pass) {
        Finish("FAILED minigun role behaviour");
        return;
    }
    reinterpret_cast<void(__thiscall*)(void*, int32_t)>(game::kRoleSelectWeapon.address)(
        g_player, 0);
    g_stage = 1;
    if (!BeginJetpackRoleTest(g_player)) {
        Finish("FAILED jetpack setup");
    }
}

void __cdecl GameProcess() {
    g_process();
    if (g_done || game::GameState() != 9 || !SaveStartReady()) {
        return;
    }
    if (!g_started && !Start()) {
        Finish("FAILED native scene setup");
        return;
    }
    if (!AuditPlayerValid() || GetTickCount() - g_started > 90000) {
        Finish("FAILED player state or observation timeout");
        return;
    }
    if (g_stage == 0) {
        RunMinigun();
    } else {
        const int result = RunJetpackRoleTest(g_player);
        if (result) {
            Finish(result > 0 ? "PASSED minigun and jetpack native roles" :
                                "FAILED jetpack role behaviour");
        }
    }
}

void Withdraw() {
    core::RemovePatternHook(game::kRoleGunFlashAlpha);
    core::RemovePatternHook(game::kRoleGunFlash);
    core::RemoveHook(game::kGameProcess);
    core::RemoveHook(game::kUpdatePads);
}

}  // namespace

game::RwFrame* WeaponRoleFrame(game::RpClump* clump, const char* name) {
    using Find = game::RwFrame*(__cdecl*)(game::RpClump*, const char*);
    return clump && clump->object.type == 2 ?
        reinterpret_cast<Find>(game::kRoleFindFrame.address)(clump, name) : nullptr;
}

float WeaponRolePoseDelta(const game::RwMatrix& left, const game::RwMatrix& right) {
    const game::RwV3d l[] = {left.right, left.up, left.at, left.pos};
    const game::RwV3d r[] = {right.right, right.up, right.at, right.pos};
    float delta = 0;
    for (size_t i = 0; i < 4; ++i) {
        const float a[] = {l[i].x, l[i].y, l[i].z};
        const float b[] = {r[i].x, r[i].y, r[i].z};
        for (size_t j = 0; j < 3; ++j) {
            if (!std::isfinite(a[j]) || !std::isfinite(b[j])) {
                return std::numeric_limits<float>::quiet_NaN();
            }
            delta = std::max(delta, std::fabs(a[j] - b[j]));
        }
    }
    return delta;
}

bool CreateWeaponRoleTestHooks() {
    char flag[4] = {};
    const DWORD size = GetEnvironmentVariableA("RESOURCESYSTEM_WEAPON_ROLE_TEST", flag, 4);
    if (!size) {
        return false;
    }
    char seed[4] = {};
    if (size != 1 || flag[0] != '1' ||
        GetEnvironmentVariableA("RESOURCESYSTEM_AUTOTEST_SEED_SLOT", seed, 4) != 1 ||
        seed[0] < '1' || seed[0] > '8') {
        core::Log("weapon roles: explicit flag 1 and seed slot 1-8 required");
        return false;
    }
    for (const auto* site : {&game::kRoleGiveWeapon, &game::kRoleSelectWeapon,
             &game::kRoleFindFrame, &game::kRoleGunFlash, &game::kRoleGunFlashAlpha,
             &game::kFindPlayerPed, &game::kSetGameClock}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    if (!PrepareJetpackRoleTest() || !PrepareSaveStart() || !PrepareAuditState() ||
        !game::VerifyAutotestSites()) {
        return false;
    }
    if (!core::CreateHook(game::kUpdatePads, reinterpret_cast<void*>(&UpdatePads),
                          reinterpret_cast<void**>(&g_pads), true) ||
        !core::CreateHook(game::kGameProcess, reinterpret_cast<void*>(&GameProcess),
                          reinterpret_cast<void**>(&g_process)) ||
        !core::CreatePatternHook(game::kRoleGunFlash, reinterpret_cast<void*>(&GunFlash),
                                 reinterpret_cast<void**>(&g_flash)) ||
        !core::CreatePatternHook(game::kRoleGunFlashAlpha,
                                 reinterpret_cast<void*>(&GunFlashAlpha),
                                 reinterpret_cast<void**>(&g_alpha))) {
        Withdraw();
        return false;
    }
    core::Log("weapon roles: installed; native pad shooting and jetpack thrust; no pose writes");
    return true;
}

}  // namespace autotest
