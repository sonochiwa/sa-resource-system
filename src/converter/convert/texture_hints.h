#pragma once

#include "converter/convert/texture_library.h"
#include "converter/json_writer.h"

#include <string>

// Texture hints of format.md 13.2, written into material extras per texture
// slot because Blender drops extras on images, textures and samplers.
namespace convert {

// rasterFormat vocabulary for a Direct3D format name (DXT1, A8R8G8B8, ...).
std::string HintRasterFormat(const std::string& direct3dFormat);

// compression that keeps the vanilla raster: bc1/bc2/bc3 for DXT1/3/5, else none.
const char* HintCompression(const std::string& direct3dFormat);

// Writes {"compression": ..., "rasterFormat": ..., "mipmaps": ...} as the field
// `slot`, so the loader builds the raster the vanilla TXD has, with
// filterMode, addressU and addressV when the loader would sample the raster
// otherwise: a slot with a glTF sampler (extrasOnly false) needs them for
// values glTF cannot name, an extras-only slot (envMap, specular, MatFX)
// for anything but linear sampling with wrap.
void WriteTextureHint(JsonWriter& json, const char* slot, const TextureImage& texture,
                      bool extrasOnly);

}
