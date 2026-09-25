#pragma once

#include "converter/format_stats.h"
#include "converter/formats/byte_reader.h"

#include <string>

// Parses collision data and adds versions, counts, surfaces and layout
// checks to the stats: a whole .col file, or the Collision Model plugin of a
// DFF clump, which holds exactly one entry.
void CheckColFile(FormatStats& stats, const std::string& file, formats::ByteSpan data);
void CheckDffCollision(FormatStats& stats, const std::string& file, formats::ByteSpan data);
