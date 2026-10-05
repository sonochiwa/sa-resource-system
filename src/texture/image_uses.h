#pragma once

#include "game/texture_types.h"
#include "model/gltf_document.h"
#include "texture/image.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// How the materials of a glb use its images (format.md 5.8, 13.2): the
// sampler of the first use and the texture hints the raster follows. Shared
// by the texture dictionary builder and validate.
namespace texture {

// How a texture samples: an explicit RW filter mode, or 0 to take point or
// linear with the mip mode the raster allows (format.md 5.8); exact means
// the filter is the stored mode, 0 included.
struct Sampling {
    uint32_t filter = 0;
    bool point = false;
    bool exact = false;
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
// first material wins. An image no material samples takes its settings
// from the asset data's "textures" (format.md 13.3) and stays unused, as
// DDS images do.
std::vector<ImageUse> CollectUses(const model::GltfDocument& document);

// What the texels of a texture with the hint hold (RasterLevels).
TextureContent ContentOf(const model::TextureHint& hint);

// A texture reference a material names in its extras, with its hint.
using ExtrasTexture = std::pair<const std::string*, const model::TextureHint*>;

// The textures a material names in its extras: the environment map, the
// specular texture and the MatFX textures.
std::vector<ExtrasTexture> ExtrasTextures(const model::MaterialExtras& extras);

// The glTF sampler with the stored RW values a texture hint carries in its
// place (format.md 13.2).
Sampling HintedSampling(const cgltf_sampler* sampler, const model::TextureHint& hint);

// The image an extras texture reference names, never a DDS image; -1 when
// none does. A name names the image of that name; a uri names a file, so
// only an image that names the same file by uri (format.md 6.4).
int ReferencedImage(const model::GltfDocument& document, const std::string& reference);

}  // namespace texture
