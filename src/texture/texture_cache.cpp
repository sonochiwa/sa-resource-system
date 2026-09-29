#include "texture/texture_cache.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "texture/bcn_encoder.h"
#include "texture/cache_key.h"
#include "texture/dds_file.h"
#include "texture/image.h"

namespace texture {
namespace {

constexpr wchar_t kCacheDirectory[] = L"\\cache\\textures\\";
// Swizzled normal maps get their own entries (bc3n), apart from a colour use
// of the same image.
constexpr char kNormalMapSuffix[] = "n";

std::wstring CachePath(const std::string& hash, const std::string& compression, bool mipmaps) {
    const std::string name = CacheFileName(hash, compression.c_str(), mipmaps);
    return core::GameDirectory() + kCacheDirectory + std::wstring(name.begin(), name.end());
}

bool ReadCached(const std::wstring& path, BlockFormat format, BlockImage& image) {
    std::vector<uint8_t> bytes;
    if (!core::FileExists(path) || !core::ReadWholeFile(path, bytes)) {
        return false;
    }
    if (!ReadDds(bytes.data(), bytes.size(), image) || image.format != format) {
        core::Log("%s: not a usable cache entry; rebuilt", core::Narrow(path).c_str());
        return false;
    }
    return true;
}

BlockImage Compress(const RgbaImage& image, BlockFormat format, bool mipmaps) {
    BlockImage blocks;
    blocks.format = format;
    blocks.alpha = format == BlockFormat::kBc1 && image.alpha;
    blocks.width = image.width;
    blocks.height = image.height;
    const bool bc1Alpha = blocks.alpha;
    blocks.levels.push_back(EncodeLevel(image, format, bc1Alpha));
    RgbaImage level = image;
    while (mipmaps && (level.width > 1 || level.height > 1)) {
        level = HalfSize(level);
        blocks.levels.push_back(EncodeLevel(level, format, bc1Alpha));
    }
    return blocks;
}

}  // namespace

bool BuildRaster(const std::vector<uint8_t>& file, const std::vector<uint8_t>* dds,
                 const std::string& compression, bool mipmaps, NativeTexture& texture,
                 CacheCounters& counters, bool normalMap) {
    std::string resolved = compression;
    RgbaImage image;
    bool decoded = false;
    if (normalMap) {
        if (compression == "bc1" || compression == "bc2") {
            core::Log("normal map: %s would lose the swizzled X; bc3 used", compression.c_str());
        }
        resolved = compression == "none" ? "none" : "bc3";
    } else if (resolved == "auto") {
        bool alpha = false;
        if (!PeekAlpha(file.data(), file.size(), alpha)) {
            decoded = DecodeImage(file.data(), file.size(), image);
            if (!decoded) {
                return false;
            }
            alpha = image.alpha;
        }
        resolved = alpha ? "bc3" : "bc1";
    }
    BlockFormat format = BlockFormat::kBc1;
    const bool compressed = BlockFormatOf(resolved, format);
    const std::string hash = compressed ? ContentHash(file.data(), file.size()) : std::string();
    const std::string token = normalMap ? resolved + kNormalMapSuffix : resolved;
    const std::wstring path = hash.empty() ? std::wstring() : CachePath(hash, token, mipmaps);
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
    if (!path.empty() && ReadCached(path, format, blocks)) {
        texture = CompressedTexture(blocks);
        ++counters.hits;
        return true;
    }
    if (!decoded && !DecodeImage(file.data(), file.size(), image)) {
        return false;
    }
    if (normalMap) {
        SwizzleNormalMap(image);
    }
    // Direct3D 9 needs whole 4x4 blocks on the top level of a DXT texture.
    if (!compressed || image.width % 4 != 0 || image.height % 4 != 0) {
        if (compressed) {
            core::Log("a %dx%d image is not made of 4x4 blocks; kept uncompressed", image.width,
                      image.height);
        }
        texture = UncompressedTexture(image, mipmaps);
        ++counters.uncompressed;
        return true;
    }
    blocks = Compress(image, format, mipmaps);
    // A swizzled normal map does not stand for its image.
    blocks.source = normalMap ? std::string() : hash;
    if (!path.empty()) {
        core::WriteWholeFile(path, WriteDds(blocks));
    }
    texture = CompressedTexture(blocks);
    ++counters.encoded;
    return true;
}

}  // namespace texture
