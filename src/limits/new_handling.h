#pragma once

#include "registry/content_scan.h"

#include <cstdint>

// Handling of vehicles with new IDs (format.md 14.2, pending-changes.md):
// each column group of asset.json handling (the car line, bike, flying,
// boat) is built as handling.cfg's parser and cHandlingDataMgr would build
// it; a group the manifest leaves out comes from the base line, the
// handling.cfg line legacyName names, else the basedOn parent's. A vehicle
// whose records all equal its base line's uses that line; any other gets
// its own handling ID (limits/handling_table.h). Vanilla records are never
// written.
namespace limits {

// Runs once the registry's model infos exist, before any vehicle is
// created.
void AssignNewHandling(const registry::Content& content);

// The handling ID a vehicle model uses, -1 for other models.
int32_t ModelHandlingId(int32_t modelId);

}  // namespace limits
