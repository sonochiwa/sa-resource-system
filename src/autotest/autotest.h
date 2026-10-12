#pragma once

// Debug-build check of the loader against the game itself. When the
// environment variable RESOURCESYSTEM_AUTOTEST names a text file of model IDs
// (one per line, # starts a comment) or is "all-vehicles" or "all-peds", the
// game skips the movies and the main menu, starts a new game, and in its
// first frame loads, dumps and releases every listed vehicle and ped, then
// quits. "texture-sets" dumps the model-less texture dictionaries instead
// (texture_set_dump.h), "upgrades" runs the upgrade table test
// (upgrade_test.h), "anims" the animation test (anim_test.h),
// "cutscenes:<plan>" the cutscene test (cutscene_test.h) and "perf" the
// performance test (perf_test.h). World objects and weapons in the list are
// dumped too, and a model list is followed by its reload pass (reload_pass.h).
// A line "stay <seconds>" keeps the game running that long after the dumps
// before it quits.
// An unreadable or empty model list fails instead of reporting finished.
// A list with a positive stay directive may intentionally name no models.
namespace autotest {

// True when the variable is set; the hooks are then queued and become live
// with core::ApplyQueuedHooks().
bool CreateAutotestHooks();

}  // namespace autotest
