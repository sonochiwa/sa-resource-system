#pragma once

#include "core/patch.h"

#include <cstdint>

// Redirects single call instructions (E8 rel32) of the executable to plugin
// functions, keeping the function each called before as the fallback.
namespace core {

// The function a call instruction at `address` targets.
void* CallTarget(uintptr_t address);

// True when the site holds its vanilla call, or a call another plugin
// redirected into the code of a loaded module (logged with the module, and
// chained through as the previous target). A call into memory that is no
// module's code is left alone.
bool CallSiteUsable(const CodeSite& site);

// Rewrites the call to target `replacement` and stores the function it
// called before in `previous`. The call is live at once, so this runs
// before the game reaches the site. False, with the code left alone, when
// the site is not usable.
bool RedirectCall(const CodeSite& site, void* replacement, void** previous);

}  // namespace core
