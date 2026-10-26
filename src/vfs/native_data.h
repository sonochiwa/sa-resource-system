#pragma once

namespace vfs {

// Install only after the serving hooks succeeded, before releasing the probe.
bool InstallNativeDataHook();

}  // namespace vfs
