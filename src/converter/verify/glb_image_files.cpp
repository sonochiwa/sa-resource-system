#include "converter/verify/glb_image_files.h"

#include "converter/ascii_text.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_reader.h"
#include "texture/cache_key.h"
#include "texture/dds_file.h"
#include "texture/image.h"
#include "vfs/logical_path.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <system_error>
#include <utility>

namespace verify {

namespace {

constexpr uint32_t kRasterFormat8888 = 0x0500;
constexpr uint32_t kRasterFormat888 = 0x0600;
constexpr uint32_t kRasterFormatMipmap = 0x8000;

bool ReadImageFile(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                   const cgltf_image* image, const std::string& uri, std::vector<uint8_t>& file,
                   std::string& error) {
    if (image != nullptr && image->buffer_view != nullptr) {
        file = glb.ImageBytes(static_cast<size_t>(image - glb.Data()->images));
        return true;
    }
    return ReadFileBytes(glbPath.parent_path() / std::filesystem::u8path(vfs::DecodeUri(uri)),
                         file, error);
}

// The DDS next to a PNG file: the same path ending in .dds.
std::filesystem::path SiblingDds(const std::filesystem::path& png) {
    std::filesystem::path dds = png;
    return ToLowerAscii(PathToUtf8(png.extension())) == ".png" ? dds.replace_extension(".dds")
                                                              : std::filesystem::path();
}

}

bool SameFile(const char* imageUri, const std::string& uri) {
    return imageUri != nullptr &&
           vfs::PathKey(vfs::DecodeUri(imageUri)) == vfs::PathKey(vfs::DecodeUri(uri));
}

bool ReadImageFiles(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                    const ImageSource& source, const std::string& uri, ImageFiles& files,
                    std::string& error) {
    if (!ReadImageFile(glb, glbPath, source.image, uri, files.file, error)) {
        return false;
    }
    std::string ignored;
    if (source.dds != nullptr) {
        const std::string ddsUri = source.dds->uri != nullptr ? source.dds->uri : "";
        files.hasDds = ReadImageFile(glb, glbPath, source.dds, ddsUri, files.dds, ignored);
    } else if (source.image == nullptr || source.image->buffer_view == nullptr) {
        const std::filesystem::path dds =
            SiblingDds(glbPath.parent_path() / std::filesystem::u8path(vfs::DecodeUri(uri)));
        std::error_code code;
        files.hasDds = !dds.empty() && std::filesystem::exists(dds, code) &&
                       ReadFileBytes(dds, files.dds, ignored);
    }
    return true;
}

void LoaderRaster(const ImageFiles& files, const Hint& hint, TextureState& texture) {
    const size_t levels =
        hint.mipmaps ? texture::FullMipCount(static_cast<int>(texture.width),
                                             static_cast<int>(texture.height))
                     : 1;
    std::string compression = hint.compression;
    if (compression == "auto") {
        compression = texture.alpha ? "bc3" : "bc1";
    }
    texture::BlockImage blocks;
    const bool compressed = texture::BlockFormatOf(compression, blocks.format);
    const std::string hash = texture::ContentHash(files.file.data(), files.file.size());
    if (compressed && files.hasDds &&
        texture::FitDds(files.dds, files.file, hash, blocks.format, hint.mipmaps, blocks) ==
            texture::DdsFit::kUsable) {
        texture.rasterFormat = texture::DxtRasterFormat(blocks);
        texture.levels = blocks.levels.size();
        texture.blocks = std::move(blocks.levels);
        return;
    }
    if (!compressed || texture.width % 4 != 0 || texture.height % 4 != 0) {
        texture.rasterFormat = (texture.alpha ? kRasterFormat8888 : kRasterFormat888) |
                               (hint.mipmaps ? kRasterFormatMipmap : 0);
        texture.levels = levels;
        return;
    }
    blocks.alpha = blocks.format == texture::BlockFormat::kBc1 && texture.alpha;
    blocks.levels.resize(levels);
    texture.rasterFormat = texture::DxtRasterFormat(blocks);
    texture.levels = blocks.levels.size();
}

}
