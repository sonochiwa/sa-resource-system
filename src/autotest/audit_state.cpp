#include "autotest/audit_state.h"

#include "core/log.h"
#include "core/pattern_hook.h"
#include "game/audit_addresses.h"
#include "game/test_addresses.h"

#include <cmath>
#include <cstdint>
#include <initializer_list>

namespace autotest {
namespace {

template <typename T>
T Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

void* Wanted() {
    using Find = void*(__cdecl*)(int32_t);
    return reinterpret_cast<Find>(game::kAuditFindPlayerWanted.address)(-1);
}

void* Player() {
    using Find = void*(__cdecl*)(int32_t);
    return reinterpret_cast<Find>(game::kFindPlayerPed.address)(-1);
}

}  // namespace

bool PrepareAuditState() {
    for (const core::PatternSite* site : {&game::kAuditFindPlayerWanted,
             &game::kAuditSetMaximumWanted, &game::kAuditSetWanted}) {
        if (!core::VerifyPattern(*site)) {
            return false;
        }
    }
    return true;
}

bool BeginAuditState() {
    void* wanted = Wanted();
    if (!wanted) {
        return false;
    }
    using Maximum = void(__cdecl*)(int32_t);
    using Set = void(__thiscall*)(void*, int32_t);
    reinterpret_cast<Maximum>(game::kAuditSetMaximumWanted.address)(0);
    reinterpret_cast<Set>(game::kAuditSetWanted.address)(wanted, 0);
    core::Log("audit tour: pursuit disabled for controlled streaming route");
    LogAuditPlayer();
    return AuditPlayerValid();
}

void LogAuditPlayer() {
    void* player = Player();
    void* wanted = Wanted();
    if (player && wanted) {
        core::Log("audit tour: player state %d health %.3f wanted %u",
                  Field<int32_t>(player, game::kAuditPedState),
                  Field<float>(player, game::kAuditPedHealth),
                  Field<uint32_t>(wanted, game::kAuditWantedLevel));
    }
}

bool AuditPlayerValid() {
    void* player = Player();
    void* wanted = Wanted();
    if (!player || !wanted) {
        return false;
    }
    const int32_t state = Field<int32_t>(player, game::kAuditPedState);
    const float health = Field<float>(player, game::kAuditPedHealth);
    const bool dead = state >= game::kAuditPedDie && state <= game::kAuditPedDieByStealth;
    if (!std::isfinite(health) || health <= 0.0f || dead ||
        state == game::kAuditPedArrested || Field<uint32_t>(wanted, game::kAuditWantedLevel)) {
        LogAuditPlayer();
        core::Log("audit tour: player state rejected; no arrest or death recovery");
        return false;
    }
    return true;
}

bool AuditPositionValid(float x, float y, float z, float centreX, float centreY, bool driving) {
    const float dx = x - centreX;
    const float dy = y - centreY;
    const float radius = driving ? 1000.0f : 150.0f;
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) &&
           dx * dx + dy * dy <= radius * radius && z >= -20.0f && z <= 500.0f;
}

}  // namespace autotest
