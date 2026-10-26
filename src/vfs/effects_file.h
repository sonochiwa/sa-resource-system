#pragma once

namespace vfs {

// Serve data/effects.fxp at the native FX project open call. Older content
// without that file keeps loading models/effects.fxp as before.
bool RedirectEffectsProject();

}  // namespace vfs
