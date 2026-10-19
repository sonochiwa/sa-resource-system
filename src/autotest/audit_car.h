#pragma once

#include <cstdint>

namespace autotest {

// Never puts the player into a wreck or changes a wreck back to player status.
bool KeepAuditCarDriving(uint8_t* car, uint8_t* player);

// Each streaming location starts with an undamaged car; this tour does not
// measure accumulated damage across unrelated teleports.
bool RepairAuditCar(uint8_t* car);

// Coast above a low cruising speed; pad input still drives the native physics.
bool AuditCarNeedsThrottle(uint8_t* car);

}  // namespace autotest
