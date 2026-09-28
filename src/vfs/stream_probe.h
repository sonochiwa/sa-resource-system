#pragma once

// CdStreamInit runs before RenderWare starts and opens MODELS\GTA3.IMG only
// to read one sector and learn whether overlapped reads work. The probe is
// pointed at the plugin's own file, so the game opens no IMG archive for it.
// When the plugin starts too late for that and the archive is gone, the
// probe fails and the game turns overlapped reads off; the streaming setup
// turns them back on before the first image opens.
namespace vfs {

// Runs first on the initialization thread, before anything slow.
void RedirectStreamProbe();

// Undoes the effect of a probe that failed; call before any streaming image
// is opened. Handles opened meanwhile without the flag still read, since
// ReadFile accepts an OVERLAPPED position for them.
void RestoreOverlappedReads();

}  // namespace vfs
