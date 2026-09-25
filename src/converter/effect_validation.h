#pragma once

#include "converter/format_stats.h"
#include "converter/formats/byte_reader.h"

#include <string>

// Parses a 2D Effect chunk and adds type counts and per-type field ranges.
void CheckEffects2d(FormatStats& stats, const std::string& file, formats::ByteSpan data);
