#pragma once

#include "clothes/clothes_plan.h"
#include "game/rw_types.h"

#include <string>

namespace clothes {

// Builds the clump CFileLoader::LoadClumpFile makes of a clothes DFF: under
// the root, one subtree per body shape (ripped, fat, normal, the file order),
// each an unnamed clump root and the skeleton, whose root joint is named after
// the shape, carries the HAnim hierarchy and holds the shape's skinned atomic.
game::RpClump* BuildClothesClump(const ClothesPlan& plan, std::string& error);

// The RW materials of normal's primitives, which all three shapes use.
void DescribeMaterials(const model::GltfDocument& document, ClothesPlan& plan);

}  // namespace clothes
