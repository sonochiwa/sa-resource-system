#pragma once

#include <cstdint>

// CdStreamRead for the virtual image: a read of a bound resource is sent to
// the resource's own file through the game's CdStream thread, so it stays
// asynchronous and passes through the plugins that patch that thread.
namespace vfs {

// Creates the CdStreamRead hook; live after core::ApplyQueuedHooks().
bool CreateReaderHook();

// Logs how many reads went to the virtual image and to each IMG archive,
// and any IMG read of a resource the virtual file system provides.
void LogReadStatistics();

// Receives the main-thread duration of every read of the virtual image, in
// QueryPerformanceCounter ticks (the performance autotest). nullptr stops it.
using ReadObserver = void (*)(int64_t ticks);
void SetReadObserver(ReadObserver observer);

}  // namespace vfs
