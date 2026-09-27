#pragma once

// The performance test (RESOURCESYSTEM_AUTOTEST=perf), run in a Debug build
// or a Release build compiled with RESOURCESYSTEM_PROFILE. The mission
// scripts are halted once the game runs. In the first frame of the new game
// every vehicle, ped and animation block is loaded and released once, timing
// each streamed conversion on the main thread. Then a fixed scene at the
// airport (20 vehicles, 20 peds, noon, sunny, no traffic) is measured for ten
// seconds: frame times and Direct3D draw calls per frame. Last, a tour of six
// places with normal traffic measures frame times and the streaming loads
// that happen while playing. Every result is a "perf:" line in the log.
namespace autotest {

// Verifies the game functions the test calls and queues its hooks.
bool StartPerfTest();

// Runs once per game frame; true when the test has finished.
bool RunPerfTestFrame();

}  // namespace autotest
