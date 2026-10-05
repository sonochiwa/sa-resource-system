#include "converter/convert/texture_library.h"

#include "converter/ascii_text.h"
#include "converter/raster_decode.h"

#pragma warning(push, 3)
#include <rw.h>
#include <src/lodepng/lodepng.h>
#pragma warning(pop)

#include <cstdlib>
#include <map>

namespace convert {

namespace {

// Direct3D 9 format codes that are not four-character codes.
struct FormatName {
    uint32_t code;
    const char* name;
};

constexpr FormatName kFormatNames[] = {
    {20, "R8G8B8"},   {21, "A8R8G8B8"}, {22, "X8R8G8B8"}, {23, "R5G6B5"},
    {24, "X1R5G5B5"}, {25, "A1R5G5B5"}, {26, "A4R4G4B4"}, {28, "A8"},
    {30, "X4R4G4B4"}, {41, "P8"},       {50, "L8"},       {51, "A8L8"},
};

std::string RasterFormatName(uint32_t code) {
    for (const FormatName& format : kFormatNames) {
        if (format.code == code) {
            return format.name;
        }
    }
    // DXT1-5 and other four-character codes are stored little-endian.
    std::string fourCc;
    for (int shift = 0; shift < 32; shift += 8) {
        const char c = static_cast<char>((code >> shift) & 0xFF);
        if (c < ' ' || c > '~') {
            return "D3DFMT " + std::to_string(code);
        }
        fourCc.push_back(c);
    }
    return fourCc;
}

struct DictionaryContext {
    TextureDictionary* dictionary;
    std::string error;
};

void ReadTexture(rw::Texture* texture, TextureImage& image, std::string& error) {
    image.name = texture->name;
    image.filterAddressing = texture->filterAddressing;
    rw::Raster* raster = texture->raster;
    if (raster == nullptr) {
        error = "texture " + image.name + " has no raster";
        return;
    }
    const bool direct3d =
        raster->platform == rw::PLATFORM_D3D8 || raster->platform == rw::PLATFORM_D3D9;
    if (direct3d) {
        const rw::d3d::D3dRaster* native = GETD3DRASTEREXT(raster);
        image.hasAlpha = native->hasAlpha;
        image.rasterFormat = RasterFormatName(native->format);
    } else {
        image.hasAlpha = (raster->format & 0x0F00) == rw::Raster::C8888;
        image.rasterFormat = "platform " + std::to_string(raster->platform);
    }
    RgbaImage rgba;
    DecodePath path = DecodePath::Librw;
    std::string decodeError;
    if (!DecodeRasterToRgba(raster, rgba, path, decodeError)) {
        error = "texture " + image.name + ": " + decodeError;
        return;
    }
    image.width = rgba.width;
    image.height = rgba.height;
    image.rgba = std::move(rgba.pixels);
}

void VisitDictionary(rw::TexDictionary* txd, void* context) {
    DictionaryContext& read = *static_cast<DictionaryContext*>(context);
    for (rw::LLLink* link = txd->textures.link.next; link != txd->textures.end();
         link = link->next) {
        read.dictionary->textures.emplace_back();
        ReadTexture(rw::Texture::fromDict(link), read.dictionary->textures.back(), read.error);
        if (!read.error.empty()) {
            return;
        }
    }
}

}

const TextureImage* TextureDictionary::Find(const std::string& textureName) const {
    const std::string wanted = ToLowerAscii(textureName);
    for (auto texture = textures.rbegin(); texture != textures.rend(); ++texture) {
        if (ToLowerAscii(texture->name) == wanted) {
            return &*texture;
        }
    }
    return nullptr;
}

std::vector<const TextureImage*> FoundTextures(const TextureDictionary& dictionary) {
    std::vector<const TextureImage*> found;
    std::map<std::string, size_t> byName;
    for (const TextureImage& texture : dictionary.textures) {
        const auto [slot, inserted] = byName.emplace(ToLowerAscii(texture.name), found.size());
        if (inserted) {
            found.push_back(&texture);
        } else {
            found[slot->second] = &texture;
        }
    }
    return found;
}

bool LoadTextureDictionary(LibrwSession& session, std::vector<uint8_t>& bytes,
                           const std::string& name, TextureDictionary& dictionary,
                           std::string& error) {
    dictionary.name = name;
    DictionaryContext context{&dictionary, std::string()};
    const LibrwLoad load = session.VisitTexDictionary(bytes, VisitDictionary, &context);
    if (!load.ok || !context.error.empty()) {
        error = name + ".txd: " + (load.ok ? context.error : load.error);
        return false;
    }
    std::vector<formats::NativeTexture> natives;
    const formats::ParseStatus status =
        formats::ParseNativeTextures(formats::ByteSpan{bytes.data(), bytes.size()}, natives);
    if (!status.Ok()) {
        error = name + ".txd: " + status.message;
        return false;
    }
    for (formats::NativeTexture& native : natives) {
        for (TextureImage& texture : dictionary.textures) {
            if (!texture.hasNative && ToLowerAscii(texture.name) == ToLowerAscii(native.name)) {
                texture.hasNative = true;
                texture.native = std::move(native);
                break;
            }
        }
    }
    return true;
}

bool EncodePng(const TextureImage& image, std::vector<uint8_t>& png, std::string& error) {
    std::vector<uint8_t> pixels;
    LodePNGColorType colourType = LCT_RGBA;
    const std::vector<uint8_t>* source = &image.rgba;
    if (!image.hasAlpha) {
        colourType = LCT_RGB;
        pixels.reserve(image.rgba.size() / 4 * 3);
        for (size_t i = 0; i + 3 < image.rgba.size(); i += 4) {
            pixels.insert(pixels.end(), image.rgba.begin() + static_cast<ptrdiff_t>(i),
                          image.rgba.begin() + static_cast<ptrdiff_t>(i + 3));
        }
        source = &pixels;
    }
    // The colour type is fixed rather than chosen by lodepng, so an alpha
    // channel in the file always means the raster had one.
    LodePNGState state;
    lodepng_state_init(&state);
    state.encoder.auto_convert = 0;
    state.info_raw.colortype = colourType;
    state.info_raw.bitdepth = 8;
    state.info_png.color.colortype = colourType;
    state.info_png.color.bitdepth = 8;
    unsigned char* out = nullptr;
    size_t size = 0;
    const unsigned result =
        lodepng_encode(&out, &size, source->data(), image.width, image.height, &state);
    lodepng_state_cleanup(&state);
    if (result != 0) {
        error = "PNG encoding of " + image.name + " failed: " + lodepng_error_text(result);
        std::free(out);
        return false;
    }
    png.assign(out, out + size);
    std::free(out);
    return true;
}

bool DecodePng(const std::vector<uint8_t>& png, uint32_t& width, uint32_t& height,
               std::vector<uint8_t>& rgba, bool& alpha, std::string& error) {
    LodePNGState state;
    lodepng_state_init(&state);
    unsigned char* out = nullptr;
    unsigned w = 0;
    unsigned h = 0;
    const unsigned result = lodepng_decode(&out, &w, &h, &state, png.data(), png.size());
    const LodePNGColorType stored = state.info_png.color.colortype;
    lodepng_state_cleanup(&state);
    if (result != 0) {
        error = std::string("PNG decoding failed: ") + lodepng_error_text(result);
        std::free(out);
        return false;
    }
    width = w;
    height = h;
    alpha = stored == LCT_RGBA || stored == LCT_GREY_ALPHA;
    rgba.assign(out, out + size_t{w} * h * 4);
    std::free(out);
    return true;
}

}
