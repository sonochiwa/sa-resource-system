#include "converter/convert/loose_textures.h"

#include "converter/convert/texture_dds.h"
#include "converter/convert/texture_hints.h"

#include <cctype>
#include <iterator>

namespace convert {

namespace {

// rwTEXTUREFILTERMODE 0-6 and rwTEXTUREADDRESSMODE 0-4 as textureSettings
// names; "nearest" and "linear" take the mip mode the raster allows.
constexpr const char* kFilterNames[] = {"none",      "nearest",          "linear",
                                        "mipNearest", "mipLinear",       "linearMipNearest",
                                        "linearMipLinear"};
constexpr const char* kWrapNames[] = {"none", "repeat", "mirror", "clamp", "border"};
constexpr uint32_t kFilterNearest = 1;
constexpr uint32_t kFilterLinear = 2;

}

std::string WrapSetting(uint32_t addressing) {
    return addressing < std::size(kWrapNames) ? kWrapNames[addressing]
                                              : std::to_string(addressing);
}

std::string FilterSetting(uint32_t filter, bool mipmaps) {
    const bool automatic = filter == kFilterNearest || filter == kFilterLinear;
    return filter < std::size(kFilterNames) && !(automatic && mipmaps) ? kFilterNames[filter]
                                                                         : std::to_string(filter);
}

void WriteSettingValue(JsonWriter& json, const char* key, const std::string& value) {
    if (!value.empty() && std::isdigit(static_cast<unsigned char>(value.front()))) {
        json.UIntField(key, std::stoul(value));
    } else {
        json.StringField(key, value);
    }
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
        const bool mipmaps = !texture->hasNative || texture->native.levels.size() > 1;
        json.BeginObjectField(texture->name);
        json.StringField("compression", HintCompression(texture->rasterFormat));
        json.StringField("rasterFormat", HintRasterFormat(texture->rasterFormat));
        json.BoolField("mipmaps", mipmaps);
        WriteSettingValue(json, "filter", FilterSetting(filterAddressing & 0xFF, mipmaps));
        WriteSettingValue(json, "wrapU", WrapSetting(filterAddressing >> 8 & 0xF));
        WriteSettingValue(json, "wrapV", WrapSetting(filterAddressing >> 12 & 0xF));
        json.EndObject();
    }
    json.EndObject();
}

}
