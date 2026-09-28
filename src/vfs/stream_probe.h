#pragma once

// CdStreamInit, early in WinMain, opens MODELS\GTA3.IMG only to read one
// sector and learn whether overlapped reads work. The probe is pointed at the
// plugin's own file, so the game opens no IMG archive for it. A probe that
// still reads a missing archive never returns: CdStreamSync waits on the
// failed read forever, before the game has a window. The main thread gets
// there a few milliseconds after the ASI loader has loaded the plugins, sooner
// than a busy machine schedules a new thread, so the redirect is made from
// DllMain.
namespace vfs {

// Called from DllMain: a byte-checked store of one operand, with nothing that
// takes a lock, loads a module or logs.
void RedirectStreamProbe();

// Logs what RedirectStreamProbe did, once the log is open.
void LogStreamProbe();

// Undoes the effect of a probe that failed; call before any streaming image
// is opened. Handles opened meanwhile without the flag still read, since
// ReadFile accepts an OVERLAPPED position for them.
void RestoreOverlappedReads();

}  // namespace vfs
