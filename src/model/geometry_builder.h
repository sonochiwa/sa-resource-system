#pragma once

#include "game/rw_types.h"
#include "model/material_builder.h"
#include "model/mesh_data.h"

#include <string>
#include <vector>

namespace model {

// Creates an unlocked RpGeometry with one RpMaterial per entry of
// `materials`, which runs parallel to mesh.materials. The geometry holds one
// reference that the caller hands to an atomic.
game::RpGeometry* CreateGeometry(const MeshData& mesh, const std::vector<MaterialSpec>& materials,
                                 std::string& error);

}  // namespace model
