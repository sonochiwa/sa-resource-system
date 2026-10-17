#pragma once

#include <string>

namespace tests {

// The clothes keys and the clothing glb plan: body shapes, joint order and
// vertex order restored through _VERTEX_ID, and the loader checks.
void RunClothesTests();

// A clothing glb of two joints and three shapes of three vertices, stored in
// the order 2, 0, 1 plus a copy of 2 with _VERTEX_ID; rippedShape is the
// bodyShape of the third mesh, fatIndices 6 gives fat normal's index buffer
// and 8 another one. pelvisTransform is JSON members, each with a trailing
// comma, put into the second joint's node (a "scale" for example).
std::string ClothesItemGlb(const char* rippedShape, int fatIndices,
                           const std::string& pelvisTransform = std::string(), int streams = 3);

}  // namespace tests
