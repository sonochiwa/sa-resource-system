#pragma once

#include "collision/col_entry.h"

#include <vector>

// The face groups of a compiled collision model (format.md 11). The engine
// tests a group's box before its faces (CCollision::ProcessColModels
// 0x4185C0, SphereCastVsEntity 0x41A820, CPlantMgr 0x5DCD80), so a group is a
// run of faces that lie together. Vanilla models have groups exactly when
// they have more than 80 faces, of at most 50 faces each.
namespace collision {

// Groups for the faces in their order: none for 80 faces or fewer; else the
// list is cut, recursively, where the face count times the horizontal area
// of the box around the face centres is least summed over both sides, until
// no range holds more than 50 faces. Each box holds its faces' corners.
std::vector<FaceGroup> GroupFaces(const FaceMesh& mesh);

}  // namespace collision
