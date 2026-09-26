#pragma once

#include <cstdint>

// Hook sites described by a byte pattern instead of exact bytes, for
// function entries whose operands another plugin may legitimately rewrite
// (Open Limit Adjuster moves the model info stores; a plugin loaded earlier
// may have put its own jump there).
namespace core {

struct PatternSite {
    const char* name;
    uintptr_t address;
    // Hex bytes separated by spaces, "??" for any byte; alternatives are
    // separated by '|', e.g. "A1 ?? ?? ?? ?? 56|E9 ?? ?? ?? ??".
    const char* pattern;
};

// Compares the running image with the pattern and logs the outcome.
bool VerifyPattern(const PatternSite& site);

// Verifies the site, then creates a MinHook detour and queues it; the hook
// is live after core::ApplyQueuedHooks(). MinHook relocates a leading jump,
// so a detour another plugin placed there keeps running after ours.
bool CreatePatternHook(const PatternSite& site, void* detour, void** original);

// Withdraws a hook that was created but not yet applied.
void RemovePatternHook(const PatternSite& site);

}  // namespace core
