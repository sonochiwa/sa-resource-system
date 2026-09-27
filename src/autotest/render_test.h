#pragma once

// Debug-build check of the PBR render path in a real game session, selected
// by RESOURCESYSTEM_RENDER_TEST naming a directory. The game skips to a new
// game and its intro cutscenes, hides the HUD and the radar, forces sunny
// weather and turns the frame limiter off. It places the infernus in the
// Grove Street cul-de-sac, male01 beside it and the test object of
// <directory>\assets\pbrtestball.glb on its other side, and holds a fixed
// camera on them. At noon and at midnight, with the PBR path on and then off
// (the stock look of the same assets), it waits for the scene to settle,
// logs the frame times and the PBR draw time over a fixed number of frames
// and writes <directory>\shots\<label>-<time>-<mode>.png, then quits.
// <label> is RESOURCESYSTEM_RENDER_LABEL, "run" when unset. Every step logs
// a line starting with "render test:".
namespace autotest {

// Queues the hooks when the variable is set; live after
// core::ApplyQueuedHooks().
bool CreateRenderTestHooks();

}  // namespace autotest
