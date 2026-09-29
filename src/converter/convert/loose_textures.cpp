#include "converter/convert/loose_textures.h"

#include "converter/convert/texture_dds.h"
#include "converter/convert/texture_hints.h"

#include <iterator>

namespace convert {

namespace {

constexpr const char* kFilterNames[] = {"linear",     "nearest",          "linear",
                                        "mipNearest", "mipLinear",        "linearMipNearest",
                                        "linearMipLinear"};

}

const char* WrapSettingName(uint32_t addressing) {
    switch (addressing) {
    case 2: return "mirror";
    case 3:
    case 4: return "clamp";
    default: return "repeat";
    }
}

const char* FilterSettingName(uint32_t filter) {
    return filter < std::size(kFilterNames) ? kFilterNames[filter] : "linear";
}

bool WriteLooseTextures(const std::vector<const TextureImage*>& textures,
                        const std::filesystem::path& directory, std::string& error) {
    for (const TextureImage* texture : textures) {
        if (!WriteTextureFiles(*texture, directory, texture->name, error)) {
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
