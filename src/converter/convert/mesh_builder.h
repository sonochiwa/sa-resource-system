#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/material_builder.h"
#include "converter/gltf/gltf_document.h"

#include <string>
#include <vector>

namespace convert {

// Pipeline Set plugin IDs of the PC game.
constexpr uint32_t kPipelineBuildingDayNight = 0x53F20098;
constexpr uint32_t kPipelineVehicle = 0x53F2009A;
constexpr uint32_t kPipelineBuilding = 0x53F2009C;

// Names of the mesh.pipeline values; nullptr for other IDs.
const char* PipelineName(uint32_t pipelineId);

// Adds one atomic's geometry as a glTF mesh in its frame's space (glTF
// axes): one primitive per material with triangles, attributes shared.
bool BuildGeometryMesh(gltf::Document& document, MaterialBuilder& materials,
                       const SourceGeometry& geometry, const SourceAtomic& atomic,
                       const std::string& name, std::vector<std::string>& notes, int& mesh,
                       std::string& error);

}
