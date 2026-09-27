#pragma once

// The PBR render pipelines. When the game sets up a vehicle, building or
// skinned atomic whose geometry has a material with PBR data, the atomic
// gets a pipeline of this plugin instead of the game's: a copy of the
// game's Direct3D 9 all-in-one pipeline with the same instancing, whose
// render callback draws the PBR meshes with the PBR shaders and hands every
// other mesh of the atomic to the game pipeline's current render callback,
// so stock materials look exactly as before and plugins that wrap the
// game's callbacks still see them. The game's own pipeline objects and
// callbacks are never changed.
namespace render {

// Verifies the code the path uses and queues its hooks; live after
// core::ApplyQueuedHooks(). False when the path stays off.
bool CreateRenderHooks();

// Switches the PBR drawing on or off at run time; off, PBR atomics are drawn
// by the game's callbacks as if they had no PBR data. On by default.
void SetPbrEnabled(bool enabled);
bool PbrEnabled();

}  // namespace render
