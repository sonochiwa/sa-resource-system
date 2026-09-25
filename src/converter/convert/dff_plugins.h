#pragma once

#include "converter/convert/dff_model.h"
#include "converter/formats/dff_structure.h"

#include <string>

// Reads the plugin chunks of each DFF object into the source model with the
// tool's parsers. Chunks the conversion does not carry are listed in
// SourceModel::unsupported; a chunk that fails to parse is an error.
namespace convert {

bool ReadFramePlugins(const formats::DffFrame& frame, size_t index, SourceModel& model,
                      std::string& error);
bool ReadGeometryPlugins(const formats::DffGeometry& geometry, size_t index, SourceModel& model,
                         std::string& error);
bool ReadMaterialPlugins(const formats::PluginList& plugins, SourceMaterial& material,
                         const std::string& where, SourceModel& model, std::string& error);
bool ReadAtomicPlugins(const formats::DffAtomic& atomic, size_t index, SourceModel& model,
                       std::string& error);
bool ReadClumpPlugins(const formats::DffClump& clump, SourceModel& model, std::string& error);

}
