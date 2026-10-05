#include "texture/texture_cache.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "texture/bcn_encoder.h"
#include "texture/cache_key.h"
#include "texture/dds_file.h"

namespace texture {
namespace {

constexpr wchar_t kCacheDirectory[] = L"\\cache\\textures\\";

// Normal maps and data textures get entries of their own (bc3n, bc1d), apart
// from a colour use of the same image: their levels differ.
std::string FormatToken(const std::string& compression, TextureContent content) {
    switch (content) {
    case TextureContent::kNormal: return compression + "n";
    case TextureContent::kData: return compression + "d";
    default: return compression;
    }
}

std::wstring CachePath(const std::string& hash, const std::string& token, bool mipmaps) {
    const std::string name = CacheFileName(hash, token, mipmaps, kEncoderVersion);
    return core::GameDirectory() + kCacheDirectory + std::wstring(name.begin(), name.end());
}

// An entry is used only when it is what the encoder writes for the image:
// its format, BC1 alpha, size, number of levels and the image it records.
bool ReadCached(const std::wstring& path, const BlockImage& expected, BlockImage& image) {
    std::vector<uint8_t> bytes;
    if (!core::FileExists(path) || !core::ReadWholeFile(path, bytes)) {
        return false;
    }
    const bool usable = ReadDds(bytes.data(), bytes.size(), image) &&
                        image.format == expected.format &&
                        (image.format != BlockFormat::kBc1 || image.alpha == expected.alpha) &&
                        image.width == expected.width && image.height == expected.height &&
                        image.levels.size() == expected.levels.size() &&
                        image.source == expected.source;
    if (!usable) {
        core::Log("%s: not a usable cache entry; rebuilt", core::Narrow(path).c_str());
    }
    return usable;
}

// The compression a texture is stored with: auto takes DXT5 for images with
// alpha and DXT1 for the others; a normal map is DXT5 unless none.
std::string Resolve(const std::string& compression, bool alpha, TextureContent content) {
    if (content == TextureContent::kNormal) {
        if (compression == "bc1" || compression == "bc2") {
            core::Log("normal map: %s would lose the swizzled X; bc3 used", compression.c_str());
        }
        return compression == "none" ? "none" : "bc3";
    }
    if (compression == "auto") {
        return alpha ? "bc3" : "bc1";
    }
    return compression;
}

}  // namespace

bool BuildRaster(const std::vector<uint8_t>& file, const std::vector<uint8_t>* dds,
                 const std::string& compression, bool mipmaps, NativeTexture& texture,
                 CacheCounters& counters, TextureContent content) {
    int width = 0;
    int height = 0;
    bool alpha = false;
    if (!PeekSize(file.data(), file.size(), width, height) ||
        !PeekAlpha(file.data(), file.size(), alpha)) {
        core::Log("the image is neither PNG nor JPEG");
        return false;
    }
    const bool normalMap = content == TextureContent::kNormal;
    const std::string resolved = Resolve(compression, alpha, content);
    BlockFormat format = BlockFormat::kBc1;
    const bool compressed = BlockFormatOf(resolved, format);
    const std::string hash = compressed ? ContentHash(file.data(), file.size()) : std::string();
    BlockImage blocks;
    if (compressed && !normalMap && dds) {
        const DdsFit fit = FitDds(*dds, file, hash, format, mipmaps, blocks);
        if (fit == DdsFit::kUsable) {
            texture = CompressedTexture(blocks);
            ++counters.carried;
            return true;
        }
        core::Log("a DDS is not used: %s", DdsFitReason(fit));
    }
    // Direct3D 9 needs whole 4x4 blocks on the top level of a DXT texture
    // the loader compresses; the cache never holds another size.
    const bool wholeBlocks = width % 4 == 0 && height % 4 == 0;
    if (compressed && !wholeBlocks) {
        core::Log("a %dx%d image is not made of 4x4 blocks; kept uncompressed", width, height);
    }
    std::wstring path;
    if (compressed && wholeBlocks && !hash.empty()) {
        BlockImage expected;
        expected.format = format;
        expected.alpha = format == BlockFormat::kBc1 && alpha;
        expected.width = width;
        expected.height = height;
        expected.levels.resize(mipmaps ? FullMipCount(width, height) : 1);
        // A swizzled normal map does not stand for its image.
        expected.source = normalMap ? std::string() : hash;
        path = CachePath(hash, FormatToken(resolved, content), mipmaps);
        if (ReadCached(path, expected, blocks)) {
            texture = CompressedTexture(blocks);
            ++counters.hits;
            return true;
        }
    }
    RgbaImage image;
    if (!DecodeImage(file.data(), file.size(), image)) {
        return false;
    }
    const std::vector<RgbaImage> levels = RasterLevels(image, mipmaps, content);
    if (!compressed || !wholeBlocks) {
        texture = UncompressedTexture(levels);
        ++counters.uncompressed;
        return true;
    }
    blocks = EncodeLevels(levels, format);
    blocks.source = normalMap ? std::string() : hash;
    if (!path.empty()) {
        core::WriteWholeFile(path, WriteDds(blocks));
    }
    texture = CompressedTexture(blocks);
    ++counters.encoded;
    return true;
}

}  // namespace texture
