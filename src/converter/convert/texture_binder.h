#pragma once

#include "converter/convert/texture_library.h"
#include "converter/gltf/gltf_document.h"

#include <map>
#include <string>
#include <vector>

namespace convert {

// Resolves material texture names the way the game does for vehicles
// (vehicle.txd first, then the model's own dictionary) and adds the glTF
// images, samplers and textures they need. Shared textures are referenced by
// URI; the model's own textures are embedded as PNG. A DXT raster also gets
// its DDS (format.md 13.1): embedded beside an embedded PNG, the file next
// to a shared one. A texture samples as its TXD entry says: the engine keeps
// the TXD's filter and addressing, not the DFF's.
class TextureBinder {
public:
    TextureBinder(gltf::Document& target, const TextureDictionary& sharedTextures,
                  const TextureDictionary& modelTextures, std::string sharedUri);

    const TextureImage* Resolve(const std::string& name) const;
    bool IsShared(const std::string& name) const;
    // glTF texture index for a base colour texture, or -1 when neither
    // dictionary has the name.
    int TextureFor(const std::string& name, std::string& error);
    // A texture of an image from outside both dictionaries (a paintjob), embedded.
    int EmbeddedTexture(const TextureImage& texture, std::string& error);
    // Value for a textureRef in extras: the relative URI of a shared texture,
    // or the name of an embedded image (added even when no material samples it).
    bool ReferenceFor(const std::string& name, std::string& reference, std::string& error);
    // The relative path of one shared texture, replacing the common prefix
    // (object textures are shared from the folder of the dictionary that held
    // them). Uris are written with their %XX escapes (vfs::EncodeUri).
    void SetSharedUri(const std::string& name, const std::string& uri);
    // The model dictionary's textures that no image of the glb embeds yet.
    std::vector<const TextureImage*> UnusedModelTextures() const;
    // Embeds a texture no material samples as an image of its own, PNG and DDS
    // (format.md 13.3), after the images added so far, even when an image of
    // its name names a shared file.
    bool EmbedUnused(const TextureImage& texture, std::string& error);

private:
    int ImageFor(const TextureImage& texture, bool shared, std::string& error);
    int AddImage(const TextureImage& texture, bool shared, std::string& error);
    int TextureOf(const TextureImage& texture, bool isShared, std::string& error);
    int SamplerFor(uint32_t filterAddressing);
    std::string SharedUri(const TextureImage& texture) const;

    gltf::Document& document;
    const TextureDictionary& shared;
    const TextureDictionary& model;
    std::string sharedUriPrefix;
    std::map<std::string, int> images;
    std::map<std::string, int> textures;
    std::map<std::string, int> samplers;
    std::map<std::string, std::string> sharedUris;
};

// glTF sampler of a RenderWare filter mode and addressing word (format.md 5.8):
// minFilter and magFilter sample as the filter mode does
// (game::kFilterSamplings).
gltf::Sampler SamplerFromRw(uint32_t filterAddressing);

}
