#pragma once

#include "converter/format_stats.h"
#include "converter/formats/dff_structure.h"
#include "converter/librw_session.h"

#include <string>

// Compares the clumps of a DFF as the tool's own layout reader sees them
// with what librw read, and for files with several clumps (the player.img
// clothes) whether the later clumps share the first clump's topology, which
// decides whether they can become morph targets.
void CheckClumps(FormatStats& stats, const std::string& file, const formats::DffFile& dff,
                 const LibrwClumpLoad& librw);
