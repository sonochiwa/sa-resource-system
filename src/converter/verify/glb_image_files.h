#pragma once

#include "converter/verify/model_state.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct cgltf_image;
struct cgltf_sampler;

namespace gltf {
class LoadedGlb;
}

// The image files of a glb as the loader reads them, for the readers of its
// sampled and unused textures (glb_textures.cpp).
namespace verify {

// Texture hints of one slot (format.md 13.2); -1 for the RW values a slot
// does not carry.
struct Hint {
    std::string compression = "auto";
    bool explicitCompression = false;
    bool mipmaps = true;
    int filterMode = -1;
    int addressU = -1;
    int addressV = -1;
};

struct ImageSource {
    const cgltf_image* image = nullptr;
    // The DDS image MSFT_texture_dds names for the image (format.md 13.1).
    const cgltf_image* dds = nullptr;
    // The file an extras reference names by uri (object textures shared from a
    // dictionary's folder) when no image of the glb holds the texture.
    std::string uri;
    const cgltf_sampler* sampler = nullptr;
    bool used = false;
    // A material's texture slot samples the image.
    bool slotUse = false;
    Hint hint;
};

// An image file and the DDS the loader reads with it.
struct ImageFiles {
    std::vector<uint8_t> file;
    std::vector<uint8_t> dds;
    bool hasDds = false;
};

// Whether an image's uri names the file a uri reference names.
bool SameFile(const char* imageUri, const std::string& uri);

// The image file and its DDS as the loader reads them (format.md 13.1): the
// DDS the image's texture names, else for a PNG file the one next to it.
bool ReadImageFiles(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                    const ImageSource& source, const std::string& uri, ImageFiles& files,
                    std::string& error);

// The raster the loader builds from an image file with an empty texture
// cache: the DXT raster of the DDS that stands for the file, else the
// compressed or uncompressed raster the hints ask for (format.md 13.1, 13.2).
void LoaderRaster(const ImageFiles& files, const Hint& hint, TextureState& texture);

}  // namespace verify
