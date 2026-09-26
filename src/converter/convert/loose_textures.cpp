#include "converter/convert/loose_textures.h"

#include "converter/convert/texture_cache_seed.h"
#include "converter/convert/texture_hints.h"
#include "converter/file_io.h"

#include <iterator>

namespace convert {

namespace {

constexpr const char* kFilterNames[] = {"linear",     "nearest",          "linear",
                                        "mipNearest", "mipLinear",        "linearMipNearest",
                                        "linearMipLinear"};

// rwTEXTUREADDRESS* 1 wrap, 2 mirror, 3 clamp; border becomes clamp.
const char* WrapSettingName(uint32_t addressing) {
    switch (addressing) {
    case 2: return "mirror";
    case 3:
    case 4: return "clamp";
    default: return "repeat";
    }
}

// textureSettings filter names of the RenderWare filter modes; 0 is linear.
const char* FilterSettingName(uint32_t filter) {
    return filter < std::size(kFilterNames) ? kFilterNames[filter] : "linear";
}

}

bool WriteLooseTextures(const std::vector<const TextureImage*>& textures,
                        const std::filesystem::path& directory,
                        const std::filesystem::path& cacheDirectory, std::string& error) {
    for (const TextureImage* texture : textures) {
        std::vector<uint8_t> png;
        if (!EncodePng(*texture, png, error) ||
            !WriteFileBytes(directory / std::filesystem::u8path(texture->name + ".png"),
                            png.data(), png.size(), error) ||
            !SeedTextureCache(*texture, png, cacheDirectory, error)) {
            return false;
        }
    }
    return true;
}

void WriteLooseTextureSettings(JsonWriter& json,
                               const std::vector<const TextureImage*>& textures) {
    if (textures.empty()) {
        return;
    }
    json.BeginObjectField("textures");
    for (const TextureImage* texture : textures) {
        const uint32_t filterAddressing = texture->filterAddressing;
        json.BeginObjectField(texture->name);
        json.StringField("compression", HintCompression(texture->rasterFormat));
        json.StringField("rasterFormat", HintRasterFormat(texture->rasterFormat));
        json.BoolField("mipmaps", !texture->hasNative || texture->native.levels.size() > 1);
        json.StringField("filter", FilterSettingName(filterAddressing & 0xFF));
        json.StringField("wrapU", WrapSettingName(filterAddressing >> 8 & 0xF));
        json.StringField("wrapV", WrapSettingName(filterAddressing >> 12 & 0xF));
        json.EndObject();
    }
    json.EndObject();
}

}
