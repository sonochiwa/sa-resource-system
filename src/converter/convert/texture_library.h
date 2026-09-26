#pragma once

#include "converter/formats/texture_native.h"
#include "converter/librw_session.h"

#include <cstdint>
#include <string>
#include <vector>

namespace convert {

// A TXD texture decoded to 8-bit RGBA, with what the dictionary says about
// sampling and the stored raster.
struct TextureImage {
    std::string name;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;
    // The raster format has an alpha channel (A8R8G8B8, DXT3, DXT1 with alpha...).
    bool hasAlpha = false;
    // Direct3D format of the stored raster: DXT1, DXT3, A8R8G8B8, X8R8G8B8, P8...
    std::string rasterFormat;
    // Filter mode (low byte) and U/V addressing (next two nibbles) of the TXD entry.
    uint32_t filterAddressing = 0;
    // The Direct3D native texture as stored, when the TXD holds one.
    bool hasNative = false;
    formats::NativeTexture native;
};

struct TextureDictionary {
    std::string name;
    std::vector<TextureImage> textures;

    // Case-insensitive, as RwTexDictionaryFindNamedTexture compares.
    const TextureImage* Find(const std::string& textureName) const;
};

bool LoadTextureDictionary(LibrwSession& session, std::vector<uint8_t>& bytes,
                           const std::string& name, TextureDictionary& dictionary,
                           std::string& error);

// PNG with an alpha channel when the raster has one, else RGB.
bool EncodePng(const TextureImage& image, std::vector<uint8_t>& png, std::string& error);
// Decodes any PNG to 8-bit RGBA; alpha tells whether the file stores an alpha channel.
bool DecodePng(const std::vector<uint8_t>& png, uint32_t& width, uint32_t& height,
               std::vector<uint8_t>& rgba, bool& alpha, std::string& error);

}
