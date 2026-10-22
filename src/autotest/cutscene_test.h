#pragma once

#include <string>

// The cutscene autotest (RESOURCESYSTEM_AUTOTEST=cutscenes:<plan file>). The
// plan lists, one per line ('#' starts a comment):
//   special <name>             loaded by name into a special character slot
//   model <name>               loaded by name into a cutscene object slot
//   cutscene <name> [seconds] [area]  played (default 5 s, current area)
// Once the starting scene is ready, every special and model entry is
// requested with CStreaming::RequestSpecialModel, dumped and released. Then
// each cutscene is loaded with CCutsceneMgr::LoadCutsceneData, dumped when
// the manager reports it loaded (the animation block is dumped as it loads),
// started, timed from native playback with the camera position logged every
// second, and deleted again, before the game quits. The mission scripts
// are held for the whole test. An explicit area streams the scene's
// interior and restores the preceding area after the cutscene is deleted.
namespace autotest {

constexpr char kCutsceneTestPrefix[] = "cutscenes:";

// Reads the plan and installs the animation dump; false when the plan or a
// game function is missing.
bool StartCutsceneTest(const std::wstring& planPath);

// Runs once per game frame; true when the test has finished.
bool RunCutsceneTestFrame();

}  // namespace autotest
