#pragma once

namespace autotest {

// Optional saved starting state for Debug acceptance runs.
bool PrepareSaveStart();
bool DriveSaveStart(void (__cdecl* updatePads)());
bool SaveStartReady();

}
