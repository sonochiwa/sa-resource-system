#include "converter/validate/dds_checks.h"

#include "texture/cache_key.h"
#include "texture/dds_file.h"
#include "texture/image.h"

namespace validate {

bool CheckDds(Report& report, const std::string& subject, const std::vector<uint8_t>& png,
              const std::vector<uint8_t>& dds, const std::string& compression, bool mipmaps,
              bool normalMap) {
    if (normalMap) {
        report.Info(subject, "a normal map is compressed from its PNG; the DDS is not used");
        return false;
    }
    std::string resolved = compression;
    bool alpha = false;
    if (resolved == "auto") {
        resolved = texture::PeekAlpha(png.data(), png.size(), alpha) && alpha ? "bc3" : "bc1";
    }
    texture::BlockFormat format = texture::BlockFormat::kBc1;
    if (!texture::BlockFormatOf(resolved, format)) {
        report.Warning(subject, "compression " + resolved + " keeps the texture uncompressed; "
                                                           "the DDS is not used",
                       "delete the DDS, or set compression to its DXT format");
        return false;
    }
    texture::BlockImage image;
    const texture::DdsFit fit = texture::FitDds(
        dds, png, texture::ContentHash(png.data(), png.size()), format, mipmaps, image);
    if (fit == texture::DdsFit::kUsable) {
        report.Info(subject, "loads from its DDS");
        return true;
    }
    if (fit == texture::DdsFit::kOtherSource) {
        report.Warning(subject, "the DDS was not made from this PNG (an edited PNG wins); the "
                                "loader compresses the PNG instead",
                       "delete the DDS; the Blender add-on leaves it out of an export whose "
                       "PNG changed");
    } else {
        report.Warning(subject, std::string("the DDS is not used: ") +
                                    texture::DdsFitReason(fit) +
                                    "; the loader compresses the PNG instead",
                       "delete the DDS, or restore the texture hints it was made for");
    }
    return false;
}

}  // namespace validate
