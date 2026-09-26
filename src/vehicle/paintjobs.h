#pragma once

#include "model/gltf_document.h"

#include <vector>

namespace vehicle {

// The paintjob texture of every KHR_materials_variants variant, in variant
// order (format.md 5.5): the base colour image the variant gives a remap
// material. At most four; nullptr for a variant without one.
std::vector<const cgltf_image*> PaintjobImages(const model::GltfDocument& document);

// Points the model's paintjob slots at the variants: variant k takes the
// k-th TXD slot the game assigned from the IMG, slots beyond the variants are
// cleared so the vanilla paintjobs do not show through.
void AssignPaintjobSlots(void* modelInfo, size_t variants, const char* modelName);

}  // namespace vehicle
