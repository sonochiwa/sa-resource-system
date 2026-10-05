#include "converter/validate/texture_checks.h"

#include "converter/validate/dds_checks.h"
#include "core/file.h"
#include "core/module.h"
#include "game/texture_types.h"
#include "model/extras.h"
#include "texture/image_uses.h"
#include "vfs/logical_path.h"

#include <cstring>
#include <filesystem>
#include <map>
#include <system_error>

namespace validate {
namespace {

constexpr uint8_t kPngSignature[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
constexpr uint8_t kJpegSignature[] = {0xFF, 0xD8, 0xFF};
// Signature, IHDR length and type, then width and height big-endian.
constexpr size_t kPngWidthOffset = 16;
constexpr size_t kPngHeaderSize = 24;
// IHDR bit depth, after width and height.
constexpr size_t kPngBitDepthOffset = 24;
constexpr uint8_t kSixteenBits = 16;
constexpr uint32_t kBlockSize = 4;

enum class UriState { kFound, kMissing, kOutsideRoot, kDataUri };

struct ImageState {
    bool readable = false;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> bytes;
};

uint32_t BigEndian(const uint8_t* bytes) {
    return (static_cast<uint32_t>(bytes[0]) << 24) | (static_cast<uint32_t>(bytes[1]) << 16) |
           (static_cast<uint32_t>(bytes[2]) << 8) | bytes[3];
}

// A uri resolves against the glb's logical directory through every layer
// (format.md 13.1); without a logical path, against the glb's folder.
UriState ResolveUri(const GlbCheck& glb, const std::string& uri, std::wstring& physical) {
    if (uri.compare(0, 5, "data:") == 0) {
        return UriState::kDataUri;
    }
    const std::string decoded = vfs::DecodeUri(uri);
    const std::string& logical = glb.Subject().logicalPath;
    if (!logical.empty()) {
        std::string target;
        if (!vfs::ResolveRelative(vfs::ParentPath(logical), decoded, target)) {
            return UriState::kOutsideRoot;
        }
        const vfs::FileEntry* file = glb.Context().index.Find(target);
        if (file) {
            physical = file->physical;
            return UriState::kFound;
        }
        return UriState::kMissing;
    }
    const std::filesystem::path path =
        std::filesystem::path(glb.Subject().physical).parent_path() / core::Widen(decoded);
    std::error_code ignored;
    if (std::filesystem::exists(path, ignored)) {
        physical = path.wstring();
        return UriState::kFound;
    }
    return UriState::kMissing;
}

void ReportUri(const GlbCheck& glb, UriState state, const std::string& subject,
               const std::string& uri) {
    switch (state) {
    case UriState::kFound:
        break;
    case UriState::kMissing:
        glb.Out().Warning(subject, "uri " + uri + " does not resolve in any layer; the texture "
                                                  "will be missing",
                          "check the relative path; base textures are named like "
                          "../../textures/shared/vehicle/vehiclegeneric256.png");
        break;
    case UriState::kOutsideRoot:
        glb.Out().Error(subject, "uri " + uri + " leaves the content root",
                        "use a path relative to the glb that stays inside the mod or base");
        break;
    case UriState::kDataUri:
        glb.Out().Warning(subject, "data: uris are not read; the texture will be missing",
                          "embed the image in the glb or reference a PNG file");
        break;
    }
}

// The loader reads a uri image anywhere in the content, but a model's built
// dictionary in the cache follows the files under textures/ only (format.md
// 13.1).
void CheckUriFolder(const GlbCheck& glb, const std::string& subject, const std::string& uri) {
    constexpr char kTextures[] = "textures/";
    const std::string& logical = glb.Subject().logicalPath;
    std::string target;
    if (logical.empty() ||
        !vfs::ResolveRelative(vfs::ParentPath(logical), vfs::DecodeUri(uri), target) ||
        vfs::PathKey(target).compare(0, sizeof(kTextures) - 1, kTextures) == 0) {
        return;
    }
    glb.Out().Warning(subject,
                      "uri " + uri + " names " + target + ", which lies outside textures/: the "
                      "game keeps the model's built dictionary until the glb or a file under "
                      "textures/ changes, so an edit of this file shows only after that",
                      "move the image under textures/ or embed it in the glb");
}

ImageState ReadImage(const GlbCheck& glb, const cgltf_image& image) {
    ImageState state;
    std::vector<uint8_t>& bytes = state.bytes;
    const std::string subject = glb.Image(&image);
    if (image.buffer_view) {
        const uint8_t* data = cgltf_buffer_view_data(image.buffer_view);
        if (data) {
            bytes.assign(data, data + image.buffer_view->size);
        }
    } else {
        const std::string uri = image.uri ? image.uri : "";
        std::wstring physical;
        const UriState uriState = ResolveUri(glb, uri, physical);
        ReportUri(glb, uriState, subject, uri);
        if (uriState != UriState::kFound || !core::ReadWholeFile(physical, bytes)) {
            return state;
        }
        CheckUriFolder(glb, subject, uri);
    }
    if (SniffImage(bytes.data(), bytes.size()) == ImageFormat::kUnknown) {
        glb.Out().Error(subject, "the image is neither PNG nor JPEG",
                        "save the texture as PNG (or JPEG without alpha)");
        return state;
    }
    state.readable = true;
    PngSize(bytes.data(), bytes.size(), state.width, state.height);
    NotePngDepth(glb.Out(), subject, bytes);
    return state;
}

// Texture names hold game::kMaxTextureName characters; of two textures of
// one name the game finds the one read last (format.md 13.1).
void CheckNames(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    // A named clump's dictionary leaves its uri images out: they name
    // vehicle.txd textures (format.md 9.3).
    const core::JsonValue* asset = glb.AssetData();
    const bool namedClump = glb.Subject().type == "clump" && asset &&
                            asset->BoolOr("loadedByName", false);
    std::map<std::string, size_t> seen;
    for (cgltf_size i = 0; i < data.images_count; ++i) {
        if (glb.Document().IsDds(&data.images[i]) || (namedClump && data.images[i].uri)) {
            continue;
        }
        const std::string name = model::ImageTextureName(&data.images[i]);
        const std::string subject = glb.Image(&data.images[i]);
        if (name.empty()) {
            glb.Out().Warning(subject, "the image has no name, so its texture has none",
                              "name the image in Blender's image editor");
            continue;
        }
        if (name.size() > game::kMaxTextureName) {
            glb.Out().Warning(subject, "texture name " + name + " is longer than 31 characters; "
                                                               "the loader leaves it out",
                              "rename the image to at most 31 characters");
            continue;
        }
        const auto [found, inserted] = seen.emplace(vfs::PathKey(name), i);
        const cgltf_image& earlier = data.images[found->second];
        const bool sameFile = data.images[i].uri && earlier.uri &&
                              vfs::PathKey(data.images[i].uri) == vfs::PathKey(earlier.uri);
        if (!inserted && !sameFile) {
            glb.Out().Warning(subject, "texture name " + name + " is also the name of " +
                                           glb.Image(&data.images[found->second]) +
                                           ", which this later image replaces in the dictionary",
                              "give each image its own name");
            found->second = i;
        }
    }
}

// The DDS next to a PNG file named by uri: the same path ending in .dds.
bool ReadSiblingDds(const GlbCheck& glb, const std::string& uri, std::vector<uint8_t>& dds) {
    constexpr size_t kExtension = 4;
    std::wstring physical;
    return uri.size() > kExtension &&
           vfs::EqualsIgnoreCase(uri.substr(uri.size() - kExtension), ".png") &&
           ResolveUri(glb, uri.substr(0, uri.size() - kExtension) + ".dds", physical) ==
               UriState::kFound &&
           core::ReadWholeFile(physical, dds);
}

// The DDS image MSFT_texture_dds names, embedded or by uri.
bool ReadDdsImage(const GlbCheck& glb, const cgltf_image& image, const std::string& subject,
                  std::vector<uint8_t>& dds) {
    if (image.buffer_view) {
        const uint8_t* data = cgltf_buffer_view_data(image.buffer_view);
        if (data) {
            dds.assign(data, data + image.buffer_view->size);
        }
        return data != nullptr;
    }
    const std::string uri = image.uri ? image.uri : "";
    std::wstring physical;
    if (ResolveUri(glb, uri, physical) != UriState::kFound ||
        !core::ReadWholeFile(physical, dds)) {
        glb.Out().Warning(subject, "the DDS " + uri + " does not resolve; the loader compresses "
                                                      "the PNG instead",
                          "fix the DDS uri or remove MSFT_texture_dds");
        return false;
    }
    return true;
}

// Each image's DDS as the loader reads it (format.md 13.1): the image a
// texture names with MSFT_texture_dds, else the file next to a uri PNG,
// judged with the hints the image loads with. True per image that loads
// from its DDS.
std::vector<bool> CheckImageDds(const GlbCheck& glb, const std::vector<ImageState>& images) {
    const cgltf_data& data = glb.Data();
    const std::vector<texture::ImageUse> uses = texture::CollectUses(glb.Document());
    std::vector<bool> carried(data.images_count, false);
    for (cgltf_size i = 0; i < data.images_count; ++i) {
        const cgltf_image& image = data.images[i];
        if (!images[i].readable) {
            continue;
        }
        const cgltf_image* link = glb.Document().Dds(&image);
        const std::string subject = glb.Image(&image);
        std::vector<uint8_t> dds;
        const bool found = link ? ReadDdsImage(glb, *link, subject, dds)
                                : image.uri && ReadSiblingDds(glb, image.uri, dds);
        const model::TextureHint& hint = uses[i].hint;
        carried[i] = found && CheckDds(glb.Out(), subject, images[i].bytes, dds, hint.compression,
                                       hint.mipmaps, hint.normalMap);
    }
    return carried;
}

// A texture reference in a material's extras (env map, specular, MatFX),
// and the image it names.
int CheckReference(const GlbCheck& glb, const cgltf_material& material, const char* slot,
                   const std::string& reference, const model::TextureHint& hint) {
    if (reference.empty()) {
        return -1;
    }
    const int image = texture::ReferencedImage(glb.Document(), reference);
    if (image >= 0 || !model::IsUriReference(reference)) {
        if (image < 0) {
            glb.Out().Warning(glb.Material(&material),
                              std::string(slot) + " texture " + reference +
                                  " is not an image of this glb; the game finds it only in a "
                                  "parent dictionary, else uses none",
                              "name an image of the glb or give a uri such as "
                              "../../textures/shared/vehicle/xvehicleenv128.png");
        }
        return image;
    }
    std::wstring physical;
    const UriState state = ResolveUri(glb, reference, physical);
    ReportUri(glb, state, glb.Material(&material), reference);
    if (state == UriState::kFound) {
        CheckUriFolder(glb, glb.Material(&material), reference);
    }
    std::vector<uint8_t> png;
    std::vector<uint8_t> dds;
    if (state == UriState::kFound && core::ReadWholeFile(physical, png) &&
        ReadSiblingDds(glb, reference, dds)) {
        CheckDds(glb.Out(), glb.Material(&material) + " " + slot + " " + reference, png, dds,
                 hint.compression, hint.mipmaps, false);
    }
    return -1;
}

// The asset data's "textures" sets the images no material samples (format.md
// 13.3); an entry for any other name does nothing.
void CheckImageSettings(const GlbCheck& glb) {
    const core::JsonValue* asset = glb.AssetData();
    const core::JsonValue* textures = asset ? asset->Find("textures") : nullptr;
    if (!textures || !textures->IsObject()) {
        return;
    }
    const cgltf_data& data = glb.Data();
    const std::vector<texture::ImageUse> uses = texture::CollectUses(glb.Document());
    for (const auto& [name, value] : textures->Members()) {
        // The entry sets every image of its name no material samples (a
        // named clump keeps its own copy of a shared texture it names by uri).
        bool named = false;
        bool unused = false;
        for (cgltf_size i = 0; i < data.images_count; ++i) {
            if (!glb.Document().IsDds(&data.images[i]) &&
                _stricmp(model::ImageTextureName(&data.images[i]).c_str(), name.c_str()) == 0) {
                named = true;
                unused = unused || !uses[i].used;
            }
        }
        if (!named) {
            glb.Out().Warning(glb.Node(glb.Root()),
                              "textures." + name + " names no image of the glb; ignored",
                              "embed the image or remove the entry");
        } else if (!unused) {
            glb.Out().Warning(glb.Node(glb.Root()),
                              "textures." + name + ": a material samples the image, so its "
                              "sampler and texture hints decide; the entry is ignored",
                              "remove the entry");
        }
    }
}

}  // namespace

ImageFormat SniffImage(const uint8_t* bytes, size_t size) {
    if (size >= sizeof(kPngSignature) &&
        std::memcmp(bytes, kPngSignature, sizeof(kPngSignature)) == 0) {
        return ImageFormat::kPng;
    }
    if (size >= sizeof(kJpegSignature) &&
        std::memcmp(bytes, kJpegSignature, sizeof(kJpegSignature)) == 0) {
        return ImageFormat::kJpeg;
    }
    return ImageFormat::kUnknown;
}

bool PngSize(const uint8_t* bytes, size_t size, uint32_t& width, uint32_t& height) {
    if (size < kPngHeaderSize || SniffImage(bytes, size) != ImageFormat::kPng) {
        return false;
    }
    width = BigEndian(bytes + kPngWidthOffset);
    height = BigEndian(bytes + kPngWidthOffset + 4);
    return true;
}

void NotePngDepth(Report& report, const std::string& subject, const std::vector<uint8_t>& png) {
    if (png.size() > kPngBitDepthOffset &&
        SniffImage(png.data(), png.size()) == ImageFormat::kPng &&
        png[kPngBitDepthOffset] == kSixteenBits) {
        report.Info(subject, "16-bit PNG: the loader keeps the high byte of each sample");
    }
}

void CheckTextures(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    std::vector<ImageState> images(data.images_count);
    for (cgltf_size i = 0; i < data.images_count; ++i) {
        if (!glb.Document().IsDds(&data.images[i])) {
            images[i] = ReadImage(glb, data.images[i]);
        }
    }
    CheckNames(glb);
    const std::vector<bool> carried = CheckImageDds(glb, images);
    CheckImageSettings(glb);
    // The first material's hint of each image decides; later explicit
    // values that differ are ignored (format.md 13.2).
    std::map<int, std::pair<std::string, const cgltf_material*>> chosen;
    for (cgltf_size i = 0; i < data.materials_count; ++i) {
        const cgltf_material& material = data.materials[i];
        const model::MaterialExtras& extras = glb.Document().Material(&material);
        const cgltf_texture* base = material.pbr_metallic_roughness.base_color_texture.texture;
        constexpr int kSlots = 6;
        const int slots[kSlots] = {
            base && base->image ? static_cast<int>(cgltf_image_index(&data, base->image)) : -1,
            CheckReference(glb, material, "envMap", extras.envMap.texture, extras.hints.envMap),
            CheckReference(glb, material, "specular", extras.specularMap.texture,
                           extras.hints.specular),
            CheckReference(glb, material, "dualTexture", extras.dualTexture.texture,
                           extras.hints.dualTexture),
            CheckReference(glb, material, "bumpMap", extras.bumpMap.texture,
                           extras.hints.bumpMap),
            CheckReference(glb, material, "bumpMap bumped", extras.bumpMap.bumpedTexture,
                           extras.hints.bumpedTexture)};
        const model::TextureHint* hints[kSlots] = {
            &extras.hints.baseColor,   &extras.hints.envMap,  &extras.hints.specular,
            &extras.hints.dualTexture, &extras.hints.bumpMap, &extras.hints.bumpedTexture};
        for (int slot = 0; slot < kSlots; ++slot) {
            const int image = slots[slot];
            const model::TextureHint& hint = *hints[slot];
            if (image < 0 || !hint.explicitCompression) {
                continue;
            }
            // A DXT raster from the DDS needs no whole blocks on top.
            const ImageState& state = images[static_cast<size_t>(image)];
            if (state.readable && hint.compression != "none" &&
                !carried[static_cast<size_t>(image)] &&
                (state.width % kBlockSize != 0 || state.height % kBlockSize != 0)) {
                glb.Out().Warning(glb.Material(&material),
                                  "compression " + hint.compression + " needs sizes that are "
                                  "multiples of 4; " + std::to_string(state.width) + "x" +
                                  std::to_string(state.height) + " stays uncompressed",
                                  "resize the image or set compression to none");
            }
            auto [entry, inserted] = chosen.emplace(image, std::make_pair(hint.compression,
                                                                         &material));
            if (!inserted && entry->second.first != hint.compression) {
                glb.Out().Warning(glb.Material(&material),
                                  "texture hint compression " + hint.compression +
                                      " conflicts with " + entry->second.first + " of " +
                                      glb.Material(entry->second.second) + "; the first wins",
                                  "use the same compression for every material of the image");
            }
        }
    }
}

}  // namespace validate
