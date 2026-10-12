#pragma once

namespace autotest {

bool PrepareContentScene();
// Waits for a playable state outside a mission, then moves to the test map.
bool ContentSceneReady();

}  // namespace autotest
