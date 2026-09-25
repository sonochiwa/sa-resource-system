#pragma once

#include "converter/format_stats.h"
#include "converter/json_writer.h"

#include <cstdint>
#include <string>

// The GTA data parser sections of report.md and report.json.
void AppendParserSections(std::string& out, const FormatStats& stats);
void WriteParsersJson(JsonWriter& json, const FormatStats& stats);

// Total failures over all parsers, for the key numbers.
uint64_t CountParserFailures(const FormatStats& stats);
