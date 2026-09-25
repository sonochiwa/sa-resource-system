#pragma once

#include "converter/format_stats.h"
#include "converter/formats/byte_reader.h"

#include <cstdint>
#include <string>

// Runs one parser over one plugin chunk and adds the result to the stats.
// file names the DFF the chunk came from.
void CheckNodeName(FormatStats& stats, const std::string& file, formats::ByteSpan data);
void CheckNightVertexColours(FormatStats& stats, const std::string& file, formats::ByteSpan data,
                             uint32_t vertexCount);
void CheckBreakable(FormatStats& stats, const std::string& file, formats::ByteSpan data);
void CheckReflectionMaterial(FormatStats& stats, const std::string& file, formats::ByteSpan data);
void CheckSpecularMaterial(FormatStats& stats, const std::string& file, formats::ByteSpan data);
void CheckPipelineSet(FormatStats& stats, const std::string& file, formats::ByteSpan data);
void CheckMaterialEffects(FormatStats& stats, const std::string& file, formats::ByteSpan data);
void CheckAtomicMaterialEffects(FormatStats& stats, const std::string& file,
                                formats::ByteSpan data);
void CheckUvAnimDictionary(FormatStats& stats, const std::string& file, formats::ByteSpan data);
