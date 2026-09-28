#pragma once

// Debug-build check that the game runs from the content alone. With
// RESOURCESYSTEM_FILE_AUDIT set, every file open of the process passes
// through hooks on CreateFileA and CreateFileW, the C runtime's fopen that
// the game and RenderWare use, and CdStreamOpen. An open of a legacy file
// (autotest/legacy_files.h), or an attempt on one that is gone, is logged at
// once as "file audit: LEGACY" with the calling code and the part of the
// session it happened in; any other file below the game directory is
// counted for the summary. The value
// "observe" only records, beside any other autotest; "tour" and "load" also
// run the session of autotest/audit_tour.h.
namespace autotest {

// Queues the hooks when the variable is set; they are live after
// core::ApplyQueuedHooks(), which the caller runs at once so that they see
// as much of the start-up as possible.
bool CreateFileAuditHooks();

bool FileAuditActive();

// Names the part of the session the following opens belong to; phase must
// be a string literal.
void SetAuditPhase(const char* phase);

// Logs every legacy file opened so far and the other files of the game
// directory, then "file audit: PASS" or "file audit: FAIL". True when no
// legacy file was opened.
bool FinishFileAudit();

}  // namespace autotest
