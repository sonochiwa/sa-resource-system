#include "object/object_txd.h"

#include "core/file.h"
#include "core/json.h"
#include "core/log.h"
#include "core/module.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "model/gltf_document.h"
#include "texture/image.h"
#include "texture/texture_native.h"
#include "vfs/object_index.h"

#include <windows.h>

#include <cstring>
#include <map>
#include <string>

namespace object {
namespace {

constexpr int32_t kModelIdCount = 20000;
constexpr size_t kMaxTextureNameLength = 31;
// rwFILTERNEAREST, LINEAR, MIPNEAREST, LINEARMIPLINEAR; rwTEXTUREADDRESSWRAP,
// MIRROR and CLAMP.
constexpr uint32_t kFilterNearest = 1;
constexpr uint32_t kFilterLinear = 2;
constexpr uint32_t kFilterMipNearest = 3;
constexpr uint32_t kFilterLinearMipLinear = 6;
constexpr uint32_t kAddressWrap = 1;
constexpr uint32_t kAddressMirror = 2;
constexpr uint32_t kAddressClamp = 3;
// Loose PNGs beside the glb (HUD icons) stay uncompressed.
constexpr const char* kLooseCompression = "none";

struct TextureEntry {
    std::string name;
    // Embedded PNG or JPEG bytes, else the file a uri names.
    std::vector<uint8_t> bytes;
    std::wstring path;
    std::string compression = "auto";
    bool mipmaps = true;
    const cgltf_sampler* sampler = nullptr;
    bool sampled = false;
};

std::vector<std::vector<int32_t>> g_modelsByTxd;

void IndexModels() {
    g_modelsByTxd.assign(static_cast<size_t>(game::TxdSlotCount()), {});
    for (int32_t id = 0; id < kModelIdCount; ++id) {
        void* modelInfo = game::ModelInfo(id);
        const int32_t txd = modelInfo ? game::ModelTxdIndex(modelInfo) : -1;
        if (txd >= 0 && static_cast<size_t>(txd) < g_modelsByTxd.size()) {
            g_modelsByTxd[static_cast<size_t>(txd)].push_back(id);
        }
    }
}

bool AllAssets(int32_t txd) {
    for (const int32_t id : g_modelsByTxd[static_cast<size_t>(txd)]) {
        if (!vfs::FindObject(id)) {
            return false;
        }
    }
    return true;
}

bool Eligible(int32_t txd) {
    if (txd < 0 || static_cast<size_t>(txd) >= g_modelsByTxd.size() ||
        g_modelsByTxd[static_cast<size_t>(txd)].empty() || !AllAssets(txd)) {
        return false;
    }
    for (size_t child = 0; child < g_modelsByTxd.size(); ++child) {
        const int32_t slot = static_cast<int32_t>(child);
        if (game::TxdParentSlot(slot) == txd && !AllAssets(slot)) {
            core::Log("TXD %d: child dictionary %d has models without assets", txd, slot);
            return false;
        }
    }
    return true;
}

uint32_t Address(cgltf_wrap_mode mode) {
    switch (mode) {
    case cgltf_wrap_mode_clamp_to_edge: return kAddressClamp;
    case cgltf_wrap_mode_mirrored_repeat: return kAddressMirror;
    default: return kAddressWrap;
    }
}

// magFilter NEAREST is point sampling, anything else linear (format.md 3.8).
uint32_t FilterAddressing(const TextureEntry& entry) {
    const cgltf_sampler* sampler = entry.sampler;
    const bool point = sampler && sampler->mag_filter == cgltf_filter_type_nearest;
    const uint32_t filter = point ? (entry.mipmaps ? kFilterMipNearest : kFilterNearest)
                                  : (entry.mipmaps ? kFilterLinearMipLinear : kFilterLinear);
    const uint32_t u = sampler ? Address(sampler->wrap_s) : kAddressWrap;
    const uint32_t v = sampler ? Address(sampler->wrap_t) : kAddressWrap;
    return filter | u << 8 | v << 12;
}

// A uri resolves against the glb's directory and must stay inside content.
bool ResolveUri(const std::wstring& directory, const std::string& uri, std::wstring& path) {
    std::wstring relative = directory + L"\\" + std::wstring(uri.begin(), uri.end());
    for (wchar_t& c : relative) {
        c = c == L'/' ? L'\\' : c;
    }
    wchar_t full[MAX_PATH] = {};
    const DWORD length = GetFullPathNameW(relative.c_str(), MAX_PATH, full, nullptr);
    if (length == 0 || length >= MAX_PATH) {
        return false;
    }
    path.assign(full, length);
    const std::wstring root = core::GameDirectory() + L"\\content";
    return path.size() > root.size() && _wcsnicmp(path.c_str(), root.c_str(), root.size()) == 0;
}

// textureHints.<slot> of a material: compression and mipmaps.
void ReadHint(const cgltf_material& material, const char* slot, TextureEntry& entry) {
    const char* json = material.extras.data;
    core::JsonValue root;
    std::string error;
    if (!json || !core::ParseJson(json, std::strlen(json), root, error)) {
        return;
    }
    const core::JsonValue* gtasa = root.Find("gtasa");
    const core::JsonValue* hints = gtasa ? gtasa->Find("textureHints") : nullptr;
    const core::JsonValue* hint = hints ? hints->Find(slot) : nullptr;
    if (hint) {
        entry.compression = hint->StringOr("compression", "auto");
        entry.mipmaps = hint->BoolOr("mipmaps", true);
    }
}

std::string ExtrasTexture(const cgltf_material& material, const char* slot) {
    const char* json = material.extras.data;
    core::JsonValue root;
    std::string error;
    if (!json || !core::ParseJson(json, std::strlen(json), root, error)) {
        return {};
    }
    const core::JsonValue* gtasa = root.Find("gtasa");
    const core::JsonValue* value = gtasa ? gtasa->Find(slot) : nullptr;
    return value ? value->StringOr("texture", "") : std::string();
}

class Collector {
public:
    explicit Collector(std::map<std::string, TextureEntry>& target) : entries(target) {}

    void AddAsset(const vfs::ObjectAsset& asset) {
        model::GltfDocument document;
        std::string error;
        if (!document.Load(asset.glbPath, error)) {
            core::Log("%s: %s; its textures are left out", asset.modelName.c_str(),
                      error.c_str());
            return;
        }
        const cgltf_data& data = document.data();
        std::vector<TextureEntry> images(data.images_count);
        for (cgltf_size i = 0; i < data.images_count; ++i) {
            ReadImage(data.images[i], asset, images[i]);
        }
        for (cgltf_size m = 0; m < data.materials_count; ++m) {
            NoteMaterial(data, data.materials[m], asset, images);
        }
        for (TextureEntry& image : images) {
            Add(std::move(image));
        }
        for (const std::wstring& file : core::ListFiles(asset.directory, L"*.png")) {
            TextureEntry loose;
            loose.name = core::Narrow(file.substr(0, file.size() - 4));
            loose.path = asset.directory + L"\\" + file;
            loose.compression = kLooseCompression;
            Add(std::move(loose));
        }
    }

private:
    void ReadImage(const cgltf_image& image, const vfs::ObjectAsset& asset, TextureEntry& entry) {
        entry.name = model::ImageTextureName(&image);
        if (image.buffer_view) {
            const uint8_t* bytes = cgltf_buffer_view_data(image.buffer_view);
            if (bytes) {
                entry.bytes.assign(bytes, bytes + image.buffer_view->size);
            }
        } else if (!image.uri || !ResolveUri(asset.directory, image.uri, entry.path)) {
            core::Log("%s: image %s has no data inside content", asset.modelName.c_str(),
                      entry.name.c_str());
            entry.name.clear();
        }
    }

    // The first material that uses an image decides its hint and sampler;
    // extras textures that no image holds come from their uri.
    void NoteMaterial(const cgltf_data& data, const cgltf_material& material,
                      const vfs::ObjectAsset& asset, std::vector<TextureEntry>& images) {
        const cgltf_texture* texture = material.pbr_metallic_roughness.base_color_texture.texture;
        if (texture && texture->image) {
            TextureEntry& entry = images[cgltf_image_index(&data, texture->image)];
            if (!entry.sampled) {
                entry.sampled = true;
                entry.sampler = texture->sampler;
                ReadHint(material, "baseColor", entry);
            }
        }
        for (const auto& [slot, hint] : {std::pair<const char*, const char*>{"envMap", "envMap"},
                                         std::pair<const char*, const char*>{"specular",
                                                                             "specular"}}) {
            const std::string reference = ExtrasTexture(material, slot);
            if (reference.empty()) {
                continue;
            }
            const std::string name = model::TextureRefName(reference);
            TextureEntry* image = nullptr;
            for (TextureEntry& candidate : images) {
                image = _stricmp(candidate.name.c_str(), name.c_str()) == 0 ? &candidate : image;
            }
            if (image && !image->sampled) {
                image->sampled = true;
                ReadHint(material, hint, *image);
            } else if (!image && reference.find('/') != std::string::npos) {
                TextureEntry file;
                file.name = name;
                if (ResolveUri(asset.directory, reference, file.path)) {
                    ReadHint(material, hint, file);
                    Add(std::move(file));
                }
            }
        }
    }

    void Add(TextureEntry entry) {
        if (entry.name.empty() || entry.name.size() > kMaxTextureNameLength) {
            return;
        }
        std::string key = entry.name;
        for (char& c : key) {
            c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        }
        entries.emplace(key, std::move(entry));
    }

    std::map<std::string, TextureEntry>& entries;
};

}  // namespace

std::vector<uint8_t> BuildObjectTxd(int32_t txdIndex) {
    if (g_modelsByTxd.empty()) {
        IndexModels();
    }
    if (!Eligible(txdIndex)) {
        return {};
    }
    const DWORD start = GetTickCount();
    std::map<std::string, TextureEntry> entries;
    Collector collector(entries);
    for (const int32_t id : g_modelsByTxd[static_cast<size_t>(txdIndex)]) {
        collector.AddAsset(*vfs::FindObject(id));
    }
    std::vector<texture::RgbaImage> images;
    images.reserve(entries.size());
    std::vector<texture::NativeTextureSpec> specs;
    for (auto& [key, entry] : entries) {
        std::vector<uint8_t> file;
        const std::vector<uint8_t>* bytes = &entry.bytes;
        if (bytes->empty()) {
            if (!core::ReadWholeFile(entry.path, file)) {
                continue;
            }
            bytes = &file;
        }
        texture::RgbaImage image;
        if (!texture::DecodeImage(bytes->data(), bytes->size(), image)) {
            core::Log("texture %s: cannot decode", entry.name.c_str());
            continue;
        }
        images.push_back(std::move(image));
        texture::NativeTextureSpec spec;
        spec.name = entry.name;
        spec.filterAddressing = FilterAddressing(entry);
        spec.mipmaps = entry.mipmaps;
        spec.image = &images.back();
        spec.encoding = texture::EncodingForHint(entry.compression, spec.image->alpha);
        specs.push_back(spec);
    }
    if (specs.empty()) {
        return {};
    }
    std::vector<uint8_t> file = texture::WriteNativeDictionary(specs);
    core::Log("TXD %d: %u textures of %u models built in %lu ms", txdIndex,
              static_cast<unsigned>(specs.size()),
              static_cast<unsigned>(g_modelsByTxd[static_cast<size_t>(txdIndex)].size()),
              GetTickCount() - start);
    return file;
}

}  // namespace object
