#pragma once

#include "game/rw_types.h"
#include "model/gltf_document.h"
#include "texture/image.h"

#include <functional>
#include <string>
#include <vector>

namespace texture {

// A texture the dictionary gets under a name of its own: a renamed copy of an
// image, or of a file by uri, that materials bind under a convention name
// (format.md 5.5); a small white texture when both are empty.
struct TextureCopy {
    const cgltf_image* image;
    std::string uri;
    std::string name;
};

struct DictionarySource {
    // Where the glb lives; uri images resolve against it.
    std::wstring glbDirectory;
    // uri images must resolve to a file inside this directory.
    std::wstring contentRoot;
    // Names the engine finds in another dictionary first (vehicle.txd):
    // images of these names are not added.
    std::function<bool(const std::string&)> providedElsewhere;
    // Images that belong in other dictionaries (paintjobs).
    std::vector<const cgltf_image*> excluded;
    std::vector<TextureCopy> copies;
};

// Builds a model's texture dictionary (format.md 10): the glb's images,
// embedded or by uri, under their names, the copies, and the loose PNG files
// of the glb's directory. Raster alpha comes from the image; filter,
// addressing and mipmaps from the first material that uses the image.
game::RwTexDictionary* BuildDictionary(const model::GltfDocument& document,
                                       const DictionarySource& source);

// A dictionary with a single image under its name (a paintjob TXD).
game::RwTexDictionary* BuildImageDictionary(const cgltf_image& image,
                                            const DictionarySource& source);

// Decodes one image of the glb, embedded or by uri; false when it cannot be read.
bool ReadImage(const cgltf_image& image, const DictionarySource& source, RgbaImage& decoded);
// Decodes a file named by a uri relative to the glb.
bool ReadUri(const char* uri, const DictionarySource& source, RgbaImage& decoded);

}  // namespace texture
