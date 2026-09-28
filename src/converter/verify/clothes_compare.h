#pragma once

#include "converter/convert/clothes_scene.h"
#include "converter/verify/clothes_glb.h"

#include <string>
#include <vector>

namespace verify {

struct ClothesReport {
    std::vector<std::string> summary;
    std::vector<std::string> explained;
    std::vector<std::string> differences;
};

// Compares a clothes glb, read as the loader reads it, with the item's three
// vanilla clumps: per shape the vertices, normals, texture coordinates and
// skin by bone ID in vanilla order, normal's triangles and materials, the
// hierarchy and inverse bind matrices. Moves a glb bound in another space
// back into the joints' rest space first, as the loader does. What an
// editor's round trip changes within rounding is explained.
void CompareClothes(const convert::ClothesModel& vanilla, ClothesGlb& glb, ClothesReport& report);

}
