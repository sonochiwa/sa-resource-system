#pragma once

#include "core/patch.h"

namespace core {

bool InitializeHooks();

// Verifies the site's bytes, then creates a MinHook detour and queues it. The
// hook is not live until ApplyQueuedHooks() runs. With overForeignDetour, a
// jump another plugin wrote over the site is accepted and chained through.
bool CreateHook(const CodeSite& site, void* detour, void** original,
                bool overForeignDetour = false);

// Withdraws a hook that was created but not yet applied.
void RemoveHook(const CodeSite& site);

// Activates every queued hook with a single suspension of the other threads.
bool ApplyQueuedHooks();

}  // namespace core
