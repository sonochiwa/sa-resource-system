#pragma once

#include "model/gltf_document.h"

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

// Builds a model's texture dictionary as a TXD file (format.md 13): the glb's
// images, embedded or by uri, under their names in image order, then the
// copies; of two textures of one name the later replaces the earlier, and
// names over 31 characters are left out (format.md 13.1). Raster format and
// mip levels follow the texture hints through the texture cache; filter and
// addressing come from the sampler of the first material that uses the image,
// and for an image no material uses from the asset data's "textures"
// (format.md 13.3). Empty on failure.
std::vector<uint8_t> BuildDictionary(const model::GltfDocument& document,
                                     const DictionarySource& source);

// One glb of a dictionary that several fill.
struct DictionaryPart {
    const model::GltfDocument* document;
    DictionarySource source;
};

// A dictionary several glbs share, as world objects share the engine's TXDs:
// each glb's images, then the environment and specular textures its
// materials name by uri. The first glb to add a name wins.
// Empty without parts or on failure.
std::vector<uint8_t> BuildSharedDictionary(const std::vector<DictionaryPart>& parts);

// A model's own dictionary that other glbs share, as vehicle upgrade parts
// share their vehicle's: the model's dictionary as BuildDictionary builds it,
// then what each member adds as in BuildSharedDictionary, except names the
// dictionary already holds and names its source finds elsewhere.
std::vector<uint8_t> BuildOwnedDictionary(const model::GltfDocument& document,
                                          const DictionarySource& source,
                                          const std::vector<DictionaryPart>& members);

// A dictionary with a single image under its name (a paintjob TXD).
std::vector<uint8_t> BuildImageDictionary(const model::GltfDocument& document,
                                          const cgltf_image& image,
                                          const DictionarySource& source);

}  // namespace texture
