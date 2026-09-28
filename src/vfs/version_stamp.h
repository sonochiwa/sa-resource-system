#pragma once

// The game reads its version text from bytes spread over
// models\coll\peds.col when RenderWare starts, and hangs when the file is
// missing. The stamp in the 1.0 US peds.col reads "Version 1.0", which the
// plugin sets without the file.
namespace vfs {

// Queues the ValidateVersion hook; live after core::ApplyQueuedHooks(),
// which must happen before the game's RenderWare start-up.
bool CreateVersionHook();

}  // namespace vfs
