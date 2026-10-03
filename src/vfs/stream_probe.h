#pragma once

// CdStreamInit, early in WinMain, opens MODELS\GTA3.IMG only to read one
// sector and learn whether overlapped reads work. A probe that reads a
// missing archive never returns: CdStreamSync waits on the failed read
// forever, before the game has a window. Its call of CdStreamOpen is
// redirected to the plugin, which opens the plugin's own file instead, so the
// game opens no IMG archive for it.
//
// The redirected call is also where the game waits for the initialization
// thread: it returns once that thread has installed every hook (or given
// up), so the hooks are live before the game reaches RenderWare, its texture
// dictionaries and its level, however the threads are scheduled. The main
// thread gets to CdStreamInit a few milliseconds after the ASI loader has
// loaded the plugins, sooner than a busy machine schedules a new thread, so
// the redirect is made from DllMain.
namespace vfs {

// Called from DllMain once the initialization thread exists: a byte-checked
// store of one call operand, with nothing that takes a lock, loads a module
// or logs.
void RedirectStreamProbe();

// Lets the probe go on; the initialization thread calls it once its hooks are
// live, or when it installs none.
void ReleaseStreamProbe();

// Logs what RedirectStreamProbe did, once the log is open.
void LogStreamProbe();

// True when the probe was redirected, so the game's probe open waits for the
// hooks.
bool StreamProbeWaits();

// Undoes the effect of a probe that failed; call before any streaming image
// is opened. Handles opened meanwhile without the flag still read, since
// ReadFile accepts an OVERLAPPED position for them.
void RestoreOverlappedReads();

}  // namespace vfs
