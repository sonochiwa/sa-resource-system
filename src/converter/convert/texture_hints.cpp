#include "converter/convert/texture_hints.h"

namespace convert {

namespace {

struct FormatHint {
    const char* direct3d;
    const char* rasterFormat;
    const char* compression;
};

constexpr FormatHint kHints[] = {
    {"DXT1", "DXT1", "bc1"},     {"DXT3", "DXT3", "bc2"},     {"DXT5", "DXT5", "bc3"},
    {"A8R8G8B8", "8888", "none"}, {"X8R8G8B8", "888", "none"}, {"R8G8B8", "888", "none"},
    {"R5G6B5", "565", "none"},   {"X1R5G5B5", "555", "none"}, {"A1R5G5B5", "1555", "none"},
    {"A4R4G4B4", "4444", "none"}, {"L8", "LUM8", "none"},     {"A8L8", "LUM8A8", "none"},
    {"P8", "PAL8", "none"},
};

const FormatHint* Find(const std::string& direct3dFormat) {
    for (const FormatHint& hint : kHints) {
        if (direct3dFormat == hint.direct3d) {
            return &hint;
        }
    }
    return nullptr;
}

}

std::string HintRasterFormat(const std::string& direct3dFormat) {
    const FormatHint* hint = Find(direct3dFormat);
    if (hint != nullptr) {
        return hint->rasterFormat;
    }
    // RasterFormatName already writes "D3DFMT <code>" for unnamed formats.
    return direct3dFormat;
}

const char* HintCompression(const std::string& direct3dFormat) {
    const FormatHint* hint = Find(direct3dFormat);
    return hint != nullptr ? hint->compression : "none";
}

void WriteTextureHint(JsonWriter& json, const char* slot, const TextureImage& texture) {
    json.BeginObjectField(slot);
    json.StringField("compression", HintCompression(texture.rasterFormat));
    json.StringField("rasterFormat", HintRasterFormat(texture.rasterFormat));
    // The mip levels of the vanilla raster.
    json.BoolField("mipmaps", !texture.hasNative || texture.native.levels.size() > 1);
    json.EndObject();
}

}
