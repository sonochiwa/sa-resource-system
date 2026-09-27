#pragma once

#include "model/mesh_data.h"

namespace model {

// Tangents for normal mapping: the glb's own when it supplied one for every
// vertex, else computed from the positions, normals and the UV set `uvSet`
// (0 or 1). Per triangle the tangent runs along +U and the bitangent along -V
// (glTF texture space, V down, normal map green up); both are accumulated
// per vertex weighted by the corner angle, the tangent is made orthogonal to
// the normal, and w records the handedness, as MikkTSpace does.
// Empty when the mesh lacks normals or that UV set.
std::vector<Tangent> MeshTangents(const MeshData& mesh, int uvSet);

}  // namespace model
