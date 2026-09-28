#pragma once

#include "registry/content_scan.h"

#include <cstdint>

// basedOn for vehicles: a new vehicle behaves like its vanilla parent
// wherever the game decides behaviour by model ID (game/parent_addresses.h):
// law enforcement and sirens, siren and roof lights, aircraft weapons and
// audio, boat buoyancy, towing, police occupants and road blocks, the
// player's rewards in special vehicles, the kill frenzy target check and
// the kill counter. SilentPatch's special vehicle features of the parent
// are registered for it too.
namespace vehicle {

// Verifies the sites and queues the entry hooks (live after
// core::ApplyQueuedHooks()); all or none. They do nothing until parents
// are known.
bool CreateParentBehaviourHooks();

// Runs once every model info exists: maps each new vehicle to the vanilla
// vehicle its basedOn chain ends at and patches the model switches.
void AdoptParentBehaviour(const registry::Content& content);

// The vanilla model a vehicle behaves as: its parent, or the model itself.
int32_t BehaviourModel(int32_t modelId);

}  // namespace vehicle
