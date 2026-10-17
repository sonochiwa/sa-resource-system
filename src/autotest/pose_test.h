#pragma once

// Optional Debug-only RESOURCESYSTEM_AUTOTEST=poses. Drives real native
// jump/fall/fire/vehicle tasks. Does not replace the animation-library test.
// By default the player uses male01. RESOURCESYSTEM_POSE_GARMENT names a
// torso clothing model instead; RESOURCESYSTEM_POSE_BODY is normal/fat/muscle.
// RESOURCESYSTEM_MOVEMENT_SHOTS optionally records one PNG per phase.
namespace autotest {

bool StartPoseTest();
bool RunPoseTestFrame();
void DrivePoseTestPad();

}  // namespace autotest
