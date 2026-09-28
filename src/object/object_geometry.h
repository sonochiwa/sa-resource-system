#pragma once

#include "model/clump_record.h"
#include "model/gltf_document.h"
#include "model/transform.h"
#include "object/object_tree.h"

#include <cstdint>
#include <string>
#include <vector>

namespace object {

// Plans one atomic's geometry from mesh nodes baked by `space` (the inverse
// of the frame the atomic hangs on, root space for atomic models), with
// vertices welded where every attribute agrees. Materials follow format.md
// 3.6 and 4.5: the tag layer material moves to index 1, textures are looked
// up in the current dictionary when the record is built, UV animations come
// with their material. The 2dfx and breakable streams, when given, go to the
// plugins' own readers then. Sets the atomic's MatFX flag (environment maps)
// and its pipeline; the frame is the caller's.
bool PlanObjectGeometry(const model::GltfDocument& document, const std::vector<MeshNode>& meshes,
                        const model::Mat4& space, std::vector<uint8_t> effects,
                        std::vector<uint8_t> breakable, model::AtomicRecord& atomic,
                        std::string& error);

}  // namespace object
