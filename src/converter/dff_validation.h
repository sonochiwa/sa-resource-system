#pragma once

#include "converter/format_stats.h"
#include "converter/formats/byte_reader.h"
#include "converter/librw_session.h"

#include <string>

// Reads a DFF's object layout without librw, runs the matching parser on
// every Rockstar plugin chunk and on the UV animation dictionary, and checks
// the clumps against what librw read.
void CheckDff(FormatStats& stats, const std::string& file, formats::ByteSpan bytes,
              const LibrwClumpLoad& librw);
