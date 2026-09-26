#include "texture/texture_native.h"

#include "texture/dxt_compressor.h"

#include <algorithm>
#include <cstring>

namespace texture {
namespace {

// RenderWare 3.6.0.3, the library stamp of the game's own files.
constexpr uint32_t kLibraryStamp = 0x1803FFFF;
constexpr uint32_t kChunkStruct = 0x01;
constexpr uint32_t kChunkExtension = 0x03;
constexpr uint32_t kChunkTextureNative = 0x15;
constexpr uint32_t kChunkTexDictionary = 0x16;
constexpr uint32_t kPlatformD3d9 = 9;
// The device ID the game's TXDs carry in the dictionary struct.
constexpr uint16_t kDeviceD3d9 = 2;
constexpr size_t kNameSize = 32;
// rwRASTERFORMAT1555, 565, 4444, 8888, 888 and MIPMAP; rwRASTERTYPETEXTURE.
constexpr uint32_t kFormat1555 = 0x0100;
constexpr uint32_t kFormat565 = 0x0200;
constexpr uint32_t kFormat4444 = 0x0300;
constexpr uint32_t kFormat8888 = 0x0500;
constexpr uint32_t kFormat888 = 0x0600;
constexpr uint32_t kFormatMipmap = 0x8000;
constexpr uint8_t kRasterTypeTexture = 4;
// Texture native flags: the raster has alpha, the data is compressed.
constexpr uint8_t kFlagAlpha = 0x01;
constexpr uint8_t kFlagCompressed = 0x08;
// D3DFORMAT values.
constexpr uint32_t kD3dA8R8G8B8 = 21;
constexpr uint32_t kD3dX8R8G8B8 = 22;
constexpr uint32_t kD3dDxt1 = 0x31545844;
constexpr uint32_t kD3dDxt3 = 0x33545844;
constexpr uint32_t kD3dDxt5 = 0x35545844;

class Writer {
public:
    void U8(uint8_t value) { bytes.push_back(value); }
    void U16(uint16_t value) {
        U8(static_cast<uint8_t>(value));
        U8(static_cast<uint8_t>(value >> 8));
    }
    void U32(uint32_t value) {
        U16(static_cast<uint16_t>(value));
        U16(static_cast<uint16_t>(value >> 16));
    }
    void Bytes(const uint8_t* data, size_t size) { bytes.insert(bytes.end(), data, data + size); }
    void Name(const std::string& name) {
        uint8_t field[kNameSize] = {};
        std::memcpy(field, name.data(), std::min(name.size(), kNameSize - 1));
        Bytes(field, kNameSize);
    }
    // Starts a chunk; its size is filled in by End.
    size_t Begin(uint32_t type) {
        U32(type);
        const size_t at = bytes.size();
        U32(0);
        U32(kLibraryStamp);
        return at;
    }
    void End(size_t at) {
        const uint32_t size = static_cast<uint32_t>(bytes.size() - at - 8);
        std::memcpy(&bytes[at], &size, sizeof(size));
    }
    void EmptyExtension() { End(Begin(kChunkExtension)); }

    std::vector<uint8_t> bytes;
};

bool IsDxt(RasterEncoding encoding) {
    return encoding == RasterEncoding::kDxt1 || encoding == RasterEncoding::kDxt3 ||
           encoding == RasterEncoding::kDxt5;
}

DxtFormat ToDxt(RasterEncoding encoding) {
    return encoding == RasterEncoding::kDxt1   ? DxtFormat::kDxt1
           : encoding == RasterEncoding::kDxt3 ? DxtFormat::kDxt3
                                               : DxtFormat::kDxt5;
}

std::vector<uint8_t> LevelBytes(const RgbaImage& image, RasterEncoding encoding) {
    if (IsDxt(encoding)) {
        return CompressDxt(image, ToDxt(encoding));
    }
    // D3D 32-bit rasters are BGRA in memory; X8R8G8B8 keeps its fourth byte at 255.
    std::vector<uint8_t> pixels(image.pixels.size());
    for (size_t i = 0; i + 3 < image.pixels.size(); i += 4) {
        pixels[i] = image.pixels[i + 2];
        pixels[i + 1] = image.pixels[i + 1];
        pixels[i + 2] = image.pixels[i];
        pixels[i + 3] = encoding == RasterEncoding::k8888 ? image.pixels[i + 3] : 255;
    }
    return pixels;
}

void WriteTexture(Writer& out, const NativeTextureSpec& spec) {
    const RgbaImage& image = *spec.image;
    std::vector<std::vector<uint8_t>> levels;
    RgbaImage level = image;
    levels.push_back(LevelBytes(level, spec.encoding));
    while (spec.mipmaps && (level.width > 1 || level.height > 1)) {
        level = HalfSize(level);
        levels.push_back(LevelBytes(level, spec.encoding));
    }
    const bool alpha = spec.encoding == RasterEncoding::kDxt3 ||
                       spec.encoding == RasterEncoding::kDxt5 ||
                       spec.encoding == RasterEncoding::k8888 ||
                       (spec.encoding == RasterEncoding::kDxt1 && image.alpha);
    uint32_t format = kFormat888;
    uint32_t d3dFormat = kD3dX8R8G8B8;
    switch (spec.encoding) {
    case RasterEncoding::kDxt1:
        format = image.alpha ? kFormat1555 : kFormat565;
        d3dFormat = kD3dDxt1;
        break;
    case RasterEncoding::kDxt3:
        format = kFormat4444;
        d3dFormat = kD3dDxt3;
        break;
    case RasterEncoding::kDxt5:
        format = kFormat4444;
        d3dFormat = kD3dDxt5;
        break;
    case RasterEncoding::k8888:
        format = kFormat8888;
        d3dFormat = kD3dA8R8G8B8;
        break;
    case RasterEncoding::k888:
        break;
    }
    const size_t native = out.Begin(kChunkTextureNative);
    const size_t data = out.Begin(kChunkStruct);
    out.U32(kPlatformD3d9);
    out.U32(spec.filterAddressing);
    out.Name(spec.name);
    out.Name(std::string());
    out.U32(format | (levels.size() > 1 ? kFormatMipmap : 0));
    out.U32(d3dFormat);
    out.U16(static_cast<uint16_t>(image.width));
    out.U16(static_cast<uint16_t>(image.height));
    out.U8(IsDxt(spec.encoding) ? 16 : 32);
    out.U8(static_cast<uint8_t>(levels.size()));
    out.U8(kRasterTypeTexture);
    out.U8(static_cast<uint8_t>((alpha ? kFlagAlpha : 0) |
                                (IsDxt(spec.encoding) ? kFlagCompressed : 0)));
    for (const std::vector<uint8_t>& bytes : levels) {
        out.U32(static_cast<uint32_t>(bytes.size()));
        out.Bytes(bytes.data(), bytes.size());
    }
    out.End(data);
    out.EmptyExtension();
    out.End(native);
}

}  // namespace

RasterEncoding EncodingForHint(const std::string& compression, bool alpha) {
    if (compression == "bc1") {
        return RasterEncoding::kDxt1;
    }
    if (compression == "bc2") {
        return RasterEncoding::kDxt3;
    }
    if (compression == "bc3") {
        return RasterEncoding::kDxt5;
    }
    if (compression == "none") {
        return alpha ? RasterEncoding::k8888 : RasterEncoding::k888;
    }
    return alpha ? RasterEncoding::kDxt5 : RasterEncoding::kDxt1;
}

std::vector<uint8_t> WriteNativeDictionary(const std::vector<NativeTextureSpec>& textures) {
    Writer out;
    const size_t dictionary = out.Begin(kChunkTexDictionary);
    const size_t header = out.Begin(kChunkStruct);
    out.U16(static_cast<uint16_t>(textures.size()));
    out.U16(kDeviceD3d9);
    out.End(header);
    for (const NativeTextureSpec& texture : textures) {
        WriteTexture(out, texture);
    }
    out.EmptyExtension();
    out.End(dictionary);
    return std::move(out.bytes);
}

}  // namespace texture
