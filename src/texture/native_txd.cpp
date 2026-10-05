#include "texture/native_txd.h"

#include "game/texture_types.h"

#include <cstring>

namespace texture {
namespace {

constexpr uint32_t kChunkStruct = 0x01;
constexpr uint32_t kChunkExtension = 0x03;
constexpr uint32_t kChunkTextureNative = 0x15;
constexpr uint32_t kChunkTexDictionary = 0x16;
// RenderWare 3.6.0.3, the library stamp of the game's files.
constexpr uint32_t kLibraryStamp = 0x1803FFFF;
constexpr uint16_t kDeviceDirect3D9 = 2;
constexpr uint32_t kPlatformDirect3D9 = 9;
constexpr size_t kNameCapacity = game::kMaxTextureName + 1;

constexpr uint32_t kRasterTypeTexture = 0x04;
constexpr uint32_t kRasterFormat8888 = 0x0500;
constexpr uint32_t kRasterFormat888 = 0x0600;
constexpr uint32_t kRasterFormatMipmap = 0x8000;
constexpr uint32_t kFormatA8R8G8B8 = 21;
constexpr uint32_t kFormatX8R8G8B8 = 22;
constexpr uint32_t kFourCcDxt1 = 0x31545844;
constexpr uint32_t kFourCcDxt3 = 0x33545844;
constexpr uint32_t kFourCcDxt5 = 0x35545844;
constexpr uint8_t kFlagAlpha = 0x01;
constexpr uint8_t kFlagCompressed = 0x08;
constexpr uint8_t kCompressedDepth = 16;
constexpr uint8_t kTrueColourDepth = 32;

// Direct3D 9 32-bit rasters store BGRA.
std::vector<uint8_t> BgraLevel(const RgbaImage& image, bool alpha) {
    std::vector<uint8_t> level(image.pixels.size());
    for (size_t i = 0; i + 3 < image.pixels.size(); i += 4) {
        level[i] = image.pixels[i + 2];
        level[i + 1] = image.pixels[i + 1];
        level[i + 2] = image.pixels[i];
        level[i + 3] = alpha ? image.pixels[i + 3] : 255;
    }
    return level;
}

void Append(std::vector<uint8_t>& out, const void* data, size_t size) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    out.insert(out.end(), bytes, bytes + size);
}

template <typename T>
void AppendValue(std::vector<uint8_t>& out, T value) {
    Append(out, &value, sizeof(value));
}

void AppendChunkHeader(std::vector<uint8_t>& out, uint32_t type, size_t size) {
    AppendValue(out, type);
    AppendValue(out, static_cast<uint32_t>(size));
    AppendValue(out, kLibraryStamp);
}

void AppendChunk(std::vector<uint8_t>& out, uint32_t type, const std::vector<uint8_t>& payload) {
    AppendChunkHeader(out, type, payload.size());
    Append(out, payload.data(), payload.size());
}

void AppendName(std::vector<uint8_t>& out, const std::string& name) {
    char field[kNameCapacity] = {};
    std::memcpy(field, name.data(), name.size() < kNameCapacity ? name.size() : kNameCapacity - 1);
    Append(out, field, sizeof(field));
}

std::vector<uint8_t> NativeStruct(const NativeTexture& texture) {
    std::vector<uint8_t> out;
    AppendValue(out, kPlatformDirect3D9);
    AppendValue(out, texture.filterAddressing);
    AppendName(out, texture.name);
    AppendName(out, std::string());
    AppendValue(out, texture.rasterFormat);
    AppendValue(out, texture.direct3dFormat);
    AppendValue(out, static_cast<uint16_t>(texture.width));
    AppendValue(out, static_cast<uint16_t>(texture.height));
    AppendValue(out, texture.depth);
    AppendValue(out, static_cast<uint8_t>(texture.levels.size()));
    AppendValue(out, static_cast<uint8_t>(kRasterTypeTexture));
    const uint8_t flags = static_cast<uint8_t>((texture.alpha ? kFlagAlpha : 0) |
                                               (texture.compressed ? kFlagCompressed : 0));
    AppendValue(out, flags);
    for (const std::vector<uint8_t>& level : texture.levels) {
        AppendValue(out, static_cast<uint32_t>(level.size()));
        Append(out, level.data(), level.size());
    }
    return out;
}

}  // namespace

NativeTexture UncompressedTexture(const std::vector<RgbaImage>& levels) {
    const RgbaImage& image = levels.front();
    const bool mipmaps = levels.size() > 1;
    NativeTexture texture;
    texture.alpha = image.alpha;
    texture.rasterFormat = (image.alpha ? kRasterFormat8888 : kRasterFormat888) |
                           (mipmaps ? kRasterFormatMipmap : 0);
    texture.direct3dFormat = image.alpha ? kFormatA8R8G8B8 : kFormatX8R8G8B8;
    texture.width = image.width;
    texture.height = image.height;
    texture.depth = kTrueColourDepth;
    for (const RgbaImage& level : levels) {
        texture.levels.push_back(BgraLevel(level, image.alpha));
    }
    return texture;
}

NativeTexture CompressedTexture(const BlockImage& image) {
    NativeTexture texture;
    texture.compressed = true;
    texture.alpha = image.format != BlockFormat::kBc1 || image.alpha;
    texture.rasterFormat = DxtRasterFormat(image);
    texture.direct3dFormat = image.format == BlockFormat::kBc1   ? kFourCcDxt1
                             : image.format == BlockFormat::kBc2 ? kFourCcDxt3
                                                                 : kFourCcDxt5;
    texture.width = image.width;
    texture.height = image.height;
    texture.depth = kCompressedDepth;
    texture.levels = image.levels;
    return texture;
}

std::vector<uint8_t> WriteTxd(const std::vector<NativeTexture>& textures) {
    std::vector<uint8_t> body;
    std::vector<uint8_t> header;
    AppendValue(header, static_cast<uint16_t>(textures.size()));
    AppendValue(header, kDeviceDirect3D9);
    AppendChunk(body, kChunkStruct, header);
    for (const NativeTexture& texture : textures) {
        std::vector<uint8_t> native;
        AppendChunk(native, kChunkStruct, NativeStruct(texture));
        AppendChunk(native, kChunkExtension, {});
        AppendChunk(body, kChunkTextureNative, native);
    }
    AppendChunk(body, kChunkExtension, {});
    std::vector<uint8_t> file;
    AppendChunk(file, kChunkTexDictionary, body);
    return file;
}

}  // namespace texture
