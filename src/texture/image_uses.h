#pragma once

#include "game/rw_types.h"
#include "model/gltf_document.h"

#include <cstdint>
#include <string>
#include <vector>

// How the materials of a glb use its images (format.md 5.8, 13.2): the
// sampler of the first use and the texture hints the raster follows. Shared
// by the texture dictionary builder and validate.
namespace texture {

// How a texture samples: an explicit RW filter mode, or 0 to take point or
// linear with the mip mode the raster allows (format.md 5.8).
struct Sampling {
    uint32_t filter = 0;
    bool point = false;
    uint32_t addressU = game::kAddressWrap;
    uint32_t addressV = game::kAddressWrap;
};

// How the materials that use an image sample it and what they hint.
struct ImageUse {
    bool used = false;
    Sampling sampling;
    model::TextureHint hint;
};

// Per image of the document: the first material sets the sampler and
// mipmaps; an explicit compression beats auto, and among explicit ones the
// first material wins. DDS images stay unused.
std::vector<ImageUse> CollectUses(const model::GltfDocument& document);

// The image an extras texture reference names, never a DDS image; -1 when
// none does.
int ImageByName(const model::GltfDocument& document, const std::string& reference);

}  // namespace texture
