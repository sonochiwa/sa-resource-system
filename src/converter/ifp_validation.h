#pragma once

#include "converter/format_stats.h"
#include "converter/formats/byte_reader.h"

#include <string>

// Parses an IFP file and adds clip, bone and key frame statistics.
void CheckIfpFile(FormatStats& stats, const std::string& file, formats::ByteSpan data);
