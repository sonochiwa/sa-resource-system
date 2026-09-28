#pragma once

#include "converter/convert/object_catalog.h"
#include "converter/gltf/glb_reader.h"
#include "converter/verify/object_state.h"

#include <filesystem>
#include <string>
#include <vector>

namespace verify {

// Reads an object or weapon glb the way the loader does (format.md 3.3, 6.3,
// 6.4, 7, 8): finds the root by role; for objs and tobj merges the meshes
// without state into the atomic and those with state damaged into the
// damaged atomic, in root space; for clump models turns every node into a
// frame named after its role or its node name; reads 2dfx, breakable,
// collision, UV animation and tag layer data. Problems are loader-level
// errors found on the way. Textures take their rasters from textureCache as
// the loader does.
bool BuildObjectGlbState(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                         const std::filesystem::path& textureCache,
                         const convert::ModelDefinition& definition, ObjectState& state,
                         std::vector<std::string>& problems, std::string& error);

}
