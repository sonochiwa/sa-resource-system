#pragma once

#include "registry/content_scan.h"

#include <cstdint>

// Handling from asset.json (format.md 5.7, 14.2): each column group of
// asset.json handling (the car line, bike, flying, boat) is built as
// handling.cfg's parser and cHandlingDataMgr would build it over a base
// line; a group the manifest leaves out or breaks comes from the base line.
// A vehicle with a vanilla ID builds over its own handling.cfg line; records
// that differ are written over that line, or become the vehicle's own records
// when another model shares the line. A new vehicle builds over the line
// legacyName names, else the basedOn parent's; when its records all equal
// that line's it uses the line, else it gets its own handling ID
// (limits/handling_table.h).
namespace limits {

// Runs once the registry's model infos exist, before any vehicle is
// created.
void AssignNewHandling(const registry::Content& content);

// The handling ID a vehicle model uses, -1 for other models.
int32_t ModelHandlingId(int32_t modelId);

}  // namespace limits
