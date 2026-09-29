#include "converter/convert/texture_hints.h"

namespace convert {

namespace {

// rwTEXTUREFILTERNEAREST, LINEAR and LINEARMIPLINEAR; rwTEXTUREADDRESSWRAP
// and CLAMP.
constexpr uint32_t kFilterNearest = 1;
constexpr uint32_t kFilterLinear = 2;
constexpr uint32_t kFilterLinearMipLinear = 6;
constexpr uint32_t kAddressWrap = 1;
constexpr uint32_t kAddressClamp = 3;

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

void WriteTextureHint(JsonWriter& json, const char* slot, const TextureImage& texture,
                      bool extrasOnly) {
    const bool mipmaps = !texture.hasNative || texture.native.levels.size() > 1;
    const uint32_t filter = texture.filterAddressing & 0xFF;
    const uint32_t addressU = texture.filterAddressing >> 8 & 0xF;
    const uint32_t addressV = texture.filterAddressing >> 12 & 0xF;
    // A glTF sampler names filter modes 1-6 and addressing 1-3 (wrap,
    // mirror, clamp); the loader samples a texture without one linearly with
    // wrap on both axes.
    const bool sampled =
        extrasOnly ? filter == (mipmaps ? kFilterLinearMipLinear : kFilterLinear) &&
                         addressU == kAddressWrap && addressV == kAddressWrap
                   : filter >= kFilterNearest && filter <= kFilterLinearMipLinear &&
                         addressU >= kAddressWrap && addressU <= kAddressClamp &&
                         addressV >= kAddressWrap && addressV <= kAddressClamp;
    json.BeginObjectField(slot);
    json.StringField("compression", HintCompression(texture.rasterFormat));
    json.StringField("rasterFormat", HintRasterFormat(texture.rasterFormat));
    // The mip levels of the vanilla raster.
    json.BoolField("mipmaps", mipmaps);
    if (!sampled) {
        json.UIntField("filterMode", filter);
        json.UIntField("addressU", addressU);
        json.UIntField("addressV", addressV);
    }
    json.EndObject();
}

}
