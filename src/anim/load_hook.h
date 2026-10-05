#pragma once

#include <cstdint>
#include <vector>

// Loads animation libraries through the game's own IFP loader. Every package
// CAnimManager::LoadAnimFile reads passes through the hook: a streamed block
// bound to a library arrives as its glb, ped.ifp at start-up and cutscene
// IFPs arrive as IFP data and are swapped for the served library of their
// block name. The glb is written out as an ANP3 package (ANPK for a
// cutscene) and handed to the original loader, which builds the
// hierarchies and sequences exactly as it would from an IFP. A library that
// fails to load falls back to the IFP.
namespace anim {

// Called after each package loaded, with its block name.
using LoadObserver = void (*)(const char* blockName);

// Verifies the sites and queues the hooks; they are live after
// core::ApplyQueuedHooks(). With serve false the hooks only observe, for
// the vanilla autotest pass.
bool CreateAnimationHooks(bool serve);

void SetLoadObserver(LoadObserver observer);

// The native package of a streamed block bound to a library, built off the
// main thread; empty for other blocks.
std::vector<uint8_t> BuildNativeBlock(int32_t index);

// Writes the served library of a cutscene as the ANPK package the cutscene
// manager hands to CAnimManager::LoadAnimFile (floats; the cutscene decides
// the compression); the hook then loads that package as it is. False when no
// library of that name is served or it cannot be read.
bool BuildCutscenePackage(const char* name, std::vector<uint8_t>& package);

}  // namespace anim
