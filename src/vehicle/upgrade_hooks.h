#pragma once

// Vehicle upgrade parts from their assets (format.md 7.4). Where the game
// reads data\carmods.dat, the tables the registry built from the upgrade
// assets and the vehicles' upgrades lists are written instead: each part's
// slot and texture lookup, the parts each vehicle takes, the wheel sets and
// the linked pairs. A garage car whose stored upgrade no longer exists (its
// mod was removed) is restored without that part. The mod garage shops of
// vehicle/upgrade_shop.h use the same tables.
namespace vehicle {

// Verifies the sites and queues the hooks (live after
// core::ApplyQueuedHooks()); all or none. Debug builds with
// RESOURCESYSTEM_CARMODS_DAT set create none, so the game reads carmods.dat
// and shopping.dat alone, for the upgrade parity test.
bool CreateUpgradeHooks();

}  // namespace vehicle
