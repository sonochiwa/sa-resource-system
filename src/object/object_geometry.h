#pragma once

#include "game/rw_types.h"
#include "model/gltf_document.h"
#include "model/transform.h"
#include "object/object_tree.h"

#include <cstdint>
#include <string>
#include <vector>

namespace object {

struct GeometryResult {
    game::RpGeometry* geometry = nullptr;
    // A material uses MatFX (environment map or UV animation).
    bool matFx = false;
    // Pipeline Set plugin ID for the atomic, 0 for none.
    uint32_t pipeline = 0;
};

// Builds one RpGeometry from mesh nodes baked by `space` (the inverse of the
// frame the atomic hangs on, root space for atomic models), with vertices
// welded where every attribute agrees. Materials follow format.md 3.6 and
// 4.5: the tag layer material moves to index 1, textures are looked up in
// the current dictionary and get the filter and addressing of the material's
// sampler (as a DFF material sets them on the shared texture), UV
// animations are attached. The 2dfx and breakable streams, when given, go
// through the plugins' own readers.
bool BuildObjectGeometry(const model::GltfDocument& document, const std::vector<MeshNode>& meshes,
                         const model::Mat4& space, const std::vector<uint8_t>& effects,
                         const std::vector<uint8_t>& breakable, GeometryResult& result,
                         std::string& error);

}  // namespace object
