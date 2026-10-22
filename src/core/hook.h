#pragma once

#include "core/patch.h"

namespace core {

bool InitializeHooks();

// Verifies the site's bytes, then creates a MinHook detour and queues it. The
// hook is not live until ApplyQueuedHooks() runs. With overForeignDetour, a
// jump another plugin wrote over the site is accepted and chained through.
bool CreateHook(const CodeSite& site, void* detour, void** original,
                bool overForeignDetour = false);

// Creates and queues a detour on a function whose bytes the plugin does not
// pin, such as an export of a system DLL; name is for the log.
bool CreateAddressHook(const char* name, void* target, void* detour, void** original);

// Withdraws a hook that was created but not yet applied.
void RemoveHook(const CodeSite& site);

// Activates every queued hook with a single suspension of the other threads,
// taken under the process-wide mutex that every plugin of this workspace
// holds around its thread freezes. Two plugins that suspend all threads at
// once from different threads suspend each other and the game hangs before
// its window appears; a holder suspended by a plugin that does not take the
// mutex is waited for only so long. Failure to acquire it leaves the queue
// unapplied, without suspending another thread.
bool ApplyQueuedHooks();

}  // namespace core
