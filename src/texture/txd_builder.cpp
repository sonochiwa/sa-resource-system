#include "texture/txd_builder.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "game/rw_api.h"
#include "model/material_builder.h"
#include "texture/image.h"
#include "texture/raster_builder.h"

#include <set>
#include <vector>

namespace texture {
namespace {

constexpr size_t kMaxTextureNameLength = 31;
constexpr uint32_t kFilterMask = 0xFF;

struct ImageUse {
    bool referenced = false;
    bool alpha = false;
    const cgltf_sampler* sampler = nullptr;
};

void NoteUse(const cgltf_data& data, const cgltf_texture_view& view, bool alpha,
             std::vector<ImageUse>& uses) {
    if (!view.texture || !view.texture->image) {
        return;
    }
    ImageUse& use = uses[cgltf_image_index(&data, view.texture->image)];
    if (!use.referenced) {
        use.sampler = view.texture->sampler;
    }
    use.referenced = true;
    use.alpha = use.alpha || alpha;
}

// Which images materials use, with alpha when any using material is not
// OPAQUE (format.md section 3.6).
std::vector<ImageUse> CollectUses(const cgltf_data& data) {
    std::vector<ImageUse> uses(data.images_count);
    for (cgltf_size i = 0; i < data.materials_count; ++i) {
        const cgltf_material& material = data.materials[i];
        const bool alpha = material.alpha_mode != cgltf_alpha_mode_opaque;
        NoteUse(data, material.pbr_metallic_roughness.base_color_texture, alpha, uses);
        NoteUse(data, material.emissive_texture, alpha, uses);
    }
    return uses;
}

// CTxdStore reads textures through RwTextureGtaStreamRead, which turns point
// sampling into linear filtering; textures built here get the same.
uint32_t GameFilterAddressing(const cgltf_sampler* sampler) {
    uint32_t value = model::SamplerFilterAddressing(sampler);
    const uint32_t filter = value & kFilterMask;
    if (filter == game::kFilterNearest) {
        value = (value & ~kFilterMask) | game::kFilterLinear;
    } else if (filter == game::kFilterMipNearest) {
        value = (value & ~kFilterMask) | game::kFilterMipLinear;
    }
    return value;
}

bool AddTexture(game::RwTexDictionary* dictionary, const std::string& name,
                const RgbaImage& image, bool alpha, uint32_t filterAddressing) {
    game::RwRaster* raster = CreateRaster(image, alpha);
    if (!raster) {
        return false;
    }
    game::RwTexture* texture = game::RwTextureCreate(raster);
    if (!texture) {
        game::RwRasterDestroy(raster);
        return false;
    }
    game::RwTextureSetName(texture, name.c_str());
    texture->filterAddressing = filterAddressing;
    game::RwTexDictionaryAddTexture(dictionary, texture);
    core::Log("texture %s: %dx%d %s", name.c_str(), image.width, image.height,
              alpha ? "8888" : "888");
    return true;
}

void AddEmbeddedImages(const model::GltfDocument& document, game::RwTexDictionary* dictionary,
                       std::set<std::string>& names) {
    const cgltf_data& data = document.data();
    const std::vector<ImageUse> uses = CollectUses(data);
    for (cgltf_size i = 0; i < data.images_count; ++i) {
        const cgltf_image& image = data.images[i];
        const std::string name = model::ImageTextureName(&image);
        if (!image.buffer_view) {
            continue;
        }
        if (name.empty() || name.size() > kMaxTextureNameLength || names.count(name) != 0) {
            core::Log("image %u: missing, too long or duplicate name, skipped",
                      static_cast<unsigned>(i));
            continue;
        }
        RgbaImage decoded;
        const uint8_t* bytes = cgltf_buffer_view_data(image.buffer_view);
        if (!bytes || !DecodeImage(bytes, image.buffer_view->size, decoded)) {
            continue;
        }
        const ImageUse& use = uses[i];
        const bool alpha = use.referenced ? use.alpha : HasTranslucentPixels(decoded);
        if (AddTexture(dictionary, name, decoded, alpha, GameFilterAddressing(use.sampler))) {
            names.insert(name);
        }
    }
}

void AddLoosePngs(const std::wstring& directory, game::RwTexDictionary* dictionary,
                  std::set<std::string>& names) {
    for (const std::wstring& file : core::ListFiles(directory, L"*.png")) {
        std::string name = core::Narrow(file.substr(0, file.size() - 4));
        if (name.size() > kMaxTextureNameLength || names.count(name) != 0) {
            continue;
        }
        std::vector<uint8_t> bytes;
        RgbaImage decoded;
        if (!core::ReadWholeFile(directory + L"\\" + file, bytes) ||
            !DecodeImage(bytes.data(), bytes.size(), decoded)) {
            continue;
        }
        if (AddTexture(dictionary, name, decoded, HasTranslucentPixels(decoded),
                       GameFilterAddressing(nullptr))) {
            names.insert(name);
        }
    }
}

}  // namespace

game::RwTexDictionary* BuildDictionary(const model::GltfDocument& document,
                                       const std::wstring& assetDirectory) {
    game::RwTexDictionary* dictionary = game::RwTexDictionaryCreate();
    if (!dictionary) {
        return nullptr;
    }
    std::set<std::string> names;
    AddEmbeddedImages(document, dictionary, names);
    AddLoosePngs(assetDirectory, dictionary, names);
    return dictionary;
}

}  // namespace texture
