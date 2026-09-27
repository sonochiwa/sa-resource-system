#pragma once

#include "converter/validate/glb_check.h"

namespace validate {

// Checks one model glb: the container, the extensions, every extras.gtasa
// against the schema, the model tree, meshes, textures, collision, 2dfx and
// the rules of the asset type.
void CheckGlbFile(const CheckContext& context, const GlbSubject& subject);

}  // namespace validate
