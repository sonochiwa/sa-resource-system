#pragma once

#include "registry/content_scan.h"

#include <cstdint>

// Handling from the vehicle glbs (format.md 7.7): the registry decided from
// their data which vehicles keep their line, which write over it and which
// get records of their own (registry/handling_plan.h). Each group of a
// vehicle's handling (the car line, bike, flying, boat) is built as
// handling.cfg's parser and cHandlingDataMgr would build it for the line the
// vehicle's IDE column names; a group the vehicle leaves out is the line's.
// Own records live under the added handling IDs (limits/handling_table.h).
namespace limits {

// Runs once the registry's model infos exist, before any vehicle is
// created.
void AssignNewHandling(const registry::Content& content);

// The handling ID a vehicle model uses, -1 for other models.
int32_t ModelHandlingId(int32_t modelId);

}  // namespace limits
