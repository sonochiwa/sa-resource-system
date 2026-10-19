#include "autotest/audit_car.h"

#include "core/log.h"
#include "game/audit_addresses.h"
#include "game/vehicle_test_addresses.h"

namespace autotest {
namespace {

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

bool Driveable(uint8_t* car) {
    return car && Field<float>(car, game::kAuditCarHealth) > 0.0f &&
           (Field<uint8_t>(car, game::kEntityStatusByte) >> game::kAuditStatusShift) !=
               game::kAuditWreckedStatus;
}

}  // namespace

bool KeepAuditCarDriving(uint8_t* car, uint8_t* player) {
    if (!Driveable(car)) {
        core::Log("audit tour: car destroyed; no driver warp or status reset");
        return false;
    }
    if (Field<void*>(car, game::kVehicleDriver) != player) {
        using Enter = bool(__cdecl*)(void*, void*, int32_t, bool);
        if (!reinterpret_cast<Enter>(game::kSetPedInCarDirect.address)(player, car, 0, true)) {
            return false;
        }
        Field<uint8_t>(car, game::kEntityStatusByte) &= game::kEntityStatusKeep;
    }
    return Field<void*>(car, game::kVehicleDriver) == player;
}

bool RepairAuditCar(uint8_t* car) {
    if (!Driveable(car)) {
        return false;
    }
    core::Log("audit tour: repair before location, previous health %.1f",
              Field<float>(car, game::kAuditCarHealth));
    using Fix = void(__thiscall*)(void*);
    reinterpret_cast<Fix>(game::kAuditFixCar.address)(car);
    Field<float>(car, game::kAuditCarHealth) = 1000.0f;
    return true;
}

bool AuditCarNeedsThrottle(uint8_t* car) {
    const auto& speed = Field<float[3]>(car, game::kPhysicalMoveSpeed);
    return speed[0] * speed[0] + speed[1] * speed[1] < 0.0225f;
}

}  // namespace autotest
