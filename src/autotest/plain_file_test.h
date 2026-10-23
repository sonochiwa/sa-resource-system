#pragma once

namespace autotest {

// Explicit Debug-only native RRR/SCM loading and byte checks, without
// starting a mission, changing a script or starting recorded-car playback.
bool CreatePlainFileTestHooks();

}  // namespace autotest
