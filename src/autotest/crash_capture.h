#pragma once

namespace autotest {

// Explicit Debug-only IPC for an external fault dumper; never handles a fault.
bool PrepareCrashCapture();

}
