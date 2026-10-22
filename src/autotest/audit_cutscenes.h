#pragma once

#include <windows.h>

namespace autotest {

// The caller selects the outside area and verifies the native manager sites.
void StartAuditCutscenes(DWORD now);

// Eight seconds per scene after native playback starts. Failed load/start
// marks routeOk false and cleans up; true means the last scene is finished.
bool RunAuditCutscenes(DWORD now, bool& routeOk);

}  // namespace autotest
