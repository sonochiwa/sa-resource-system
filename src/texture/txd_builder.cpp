#include "texture/txd_builder.h"

#include "core/file.h"
#include "core/json.h"
#include "core/log.h"
#include "core/module.h"
#include "game/texture_types.h"
#include "registry/content_scan.h"
#include "texture/image_uses.h"
#include "texture/native_txd.h"
#include "texture/texture_cache.h"
#include "texture/texture_settings.h"
#include "vfs/logical_path.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <utility>

namespace texture {
namespace {

constexpr size_t kMaxTextureNameLength = 31;
constexpr int kWhiteSize = 4;
constexpr uint8_t kWhite = 255;

// Point or linear with the mip mode the raster allows, unless the filter
// mode is explicit (format.md 5.8).
uint32_t FilterAddressing(const ImageUse& use) {
    const Sampling& s = use.sampling;
    const bool mipmaps = use.hint.mipmaps;
    uint32_t filter = s.filter;
    if (!s.exact && filter == 0 && s.point) {
        filter = mipmaps ? game::kFilterMipNearest : game::kFilterNearest;
    } else if (!s.exact && filter == 0) {
        filter = mipmaps ? game::kFilterLinearMipLinear : game::kFilterLinear;
    }
    return (filter & 0xFF) | (s.addressU & 0xF) << 8 | (s.addressV & 0xF) << 12;
}

// The settings of a loose PNG in asset.json "textures" (asset.schema.json
// textureSettings); defaults without an entry.
ImageUse LooseUse(const core::JsonValue* settings) {
    ImageUse use;
    if (!settings || !settings->IsObject()) {
        return use;
    }
    const std::string compression = settings->StringOr("compression", "auto");
    use.hint.explicitCompression = compression == "none" || compression == "bc1" ||
                                   compression == "bc2" || compression == "bc3";
    use.hint.compression = use.hint.explicitCompression ? compression : "auto";
    use.hint.mipmaps = settings->BoolOr("mipmaps", true);
    const uint32_t word = SettingsFilterAddressing(
        SettingText(settings->Find("filter"), "linear"),
        SettingText(settings->Find("wrapU"), "repeat"),
        SettingText(settings->Find("wrapV"), "repeat"), use.hint.mipmaps);
    use.sampling.filter = word & 0xFF;
    use.sampling.exact = true;
    use.sampling.addressU = word >> 8 & 0xF;
    use.sampling.addressV = word >> 12 & 0xF;
    return use;
}

// A uri, its %XX escapes decoded, resolves against the glb's directory and
// must stay inside the content root.
bool ResolveUri(const DictionarySource& source, const char* uri, std::wstring& path) {
    const std::string decoded = vfs::DecodeUri(uri);
    std::wstring relative =
        source.glbDirectory + L"\\" + std::wstring(decoded.begin(), decoded.end());
    for (wchar_t& c : relative) {
        c = c == L'/' ? L'\\' : c;
    }
    wchar_t full[MAX_PATH] = {};
    const DWORD length = GetFullPathNameW(relative.c_str(), MAX_PATH, full, nullptr);
    if (length == 0 || length >= MAX_PATH) {
        return false;
    }
    path.assign(full, length);
    const std::wstring& root = source.contentRoot;
    return path.size() > root.size() && _wcsnicmp(path.c_str(), root.c_str(), root.size()) == 0 &&
           path[root.size()] == L'\\';
}

// A file the glb's own layer lacks is looked up through the other layers, so a
// mod's glb can name base textures by the path they have in the base.
bool ReadUri(const char* uri, const DictionarySource& source, std::vector<uint8_t>& file,
             bool optional = false, std::wstring* resolved = nullptr) {
    std::wstring path;
    const bool local = ResolveUri(source, uri, path) && core::FileExists(path);
    if (!local && !registry::ResolveContentUri(source.glbDirectory, uri, path)) {
        if (!optional) {
            core::Log("image %s: uri missing or outside the content folder", uri);
        }
        return false;
    }
    if (resolved) {
        *resolved = path;
    }
    return core::ReadWholeFile(path, file);
}

// An image file and the DDS that comes with it (format.md 13.1).
struct ImageFile {
    std::vector<uint8_t> bytes;
    // The file a uri names; empty for an embedded image.
    std::wstring path;
    std::vector<uint8_t> dds;
    bool hasDds = false;

    const std::vector<uint8_t>* Dds() const { return hasDds ? &dds : nullptr; }
};

// The DDS next to a PNG file: the same path ending in .dds; empty for a
// file that is no PNG.
std::string SiblingDds(const std::string& path) {
    constexpr size_t kExtension = 4;
    if (path.size() <= kExtension ||
        _stricmp(path.c_str() + path.size() - kExtension, ".png") != 0) {
        return std::string();
    }
    return path.substr(0, path.size() - kExtension) + ".dds";
}

bool ReadUriImage(const std::string& uri, const DictionarySource& source, ImageFile& file) {
    if (!ReadUri(uri.c_str(), source, file.bytes, false, &file.path)) {
        return false;
    }
    const std::string dds = SiblingDds(uri);
    file.hasDds = !dds.empty() && ReadUri(dds.c_str(), source, file.dds, true);
    return true;
}

bool ReadImageBytes(const cgltf_image& image, const DictionarySource& source,
                    std::vector<uint8_t>& file) {
    if (image.buffer_view) {
        const uint8_t* bytes = cgltf_buffer_view_data(image.buffer_view);
        if (bytes) {
            file.assign(bytes, bytes + image.buffer_view->size);
        }
        return bytes != nullptr;
    }
    return ReadUri(image.uri ? image.uri : "", source, file);
}

// The DDS of an image is the one its texture names; a uri image without one
// takes the DDS next to its file.
bool ReadImageFile(const model::GltfDocument& document, const cgltf_image& image,
                   const DictionarySource& source, ImageFile& file) {
    const cgltf_image* dds = document.Dds(&image);
    if (!dds && image.uri) {
        return ReadUriImage(image.uri, source, file);
    }
    const bool read = image.uri ? ReadUri(image.uri, source, file.bytes, false, &file.path)
                                : ReadImageBytes(image, source, file.bytes);
    if (!read) {
        return false;
    }
    file.hasDds = dds && ReadImageBytes(*dds, source, file.dds);
    return true;
}

class Builder {
public:
    Builder(const model::GltfDocument& document, const DictionarySource& source)
        : document_(&document), source_(&source), uses_(CollectUses(document)) {
        QueryPerformanceCounter(&start_);
    }

    // The next glb of a dictionary that several fill; names an earlier glb
    // added are kept without a word.
    void Bind(const model::GltfDocument& document, const DictionarySource& source) {
        document_ = &document;
        source_ = &source;
        uses_ = CollectUses(document);
        ++part_;
    }

    // Extras textures the materials name by uri without an image of the glb:
    // object textures shared from a dictionary's folder.
    void AddExtrasUris() {
        const cgltf_data& data = document_->data();
        for (cgltf_size i = 0; i < data.materials_count; ++i) {
            const model::MaterialExtras& extras = document_->Material(&data.materials[i]);
            for (const auto& [reference, hint] : ExtrasTextures(extras)) {
                const std::string name = model::TextureRefName(*reference);
                ImageFile file;
                if (reference->find('/') != std::string::npos && !Known(name) &&
                    !source_->providedElsewhere(name) && ImageByName(*document_, *reference) < 0 &&
                    ReadUriImage(*reference, *source_, file)) {
                    Add(name, file, ImageUse{true, HintedSampling(nullptr, *hint), *hint});
                }
            }
        }
    }

    void AddImages() {
        const cgltf_data& data = document_->data();
        for (cgltf_size i = 0; i < data.images_count; ++i) {
            const std::string name = model::ImageTextureName(&data.images[i]);
            const auto& excluded = source_->excluded;
            if (document_->IsDds(&data.images[i]) || source_->providedElsewhere(name) ||
                std::find(excluded.begin(), excluded.end(), &data.images[i]) != excluded.end()) {
                continue;
            }
            AddImage(name, data.images[i]);
        }
    }

    void AddImage(const std::string& name, const cgltf_image& image) {
        ImageFile file;
        if (!Known(name) && ReadImageFile(*document_, image, *source_, file)) {
            Add(name, file, uses_[cgltf_image_index(&document_->data(), &image)]);
        }
    }

    void AddCopies() {
        for (const TextureCopy& copy : source_->copies) {
            ImageFile file;
            if (copy.image) {
                AddImage(copy.name, *copy.image);
            } else if (copy.uri.empty()) {
                AddWhite(copy.name);
            } else if (ReadUriImage(copy.uri, *source_, file)) {
                Add(copy.name, file, ImageUse{});
            }
        }
    }

    // Loose PNG files take their settings and their order from the asset's
    // manifest.
    void AddLoosePngs() {
        const std::wstring& directory = source_->glbDirectory;
        const std::vector<std::wstring> files = core::ListFiles(directory, L"*.png");
        core::JsonValue manifest;
        std::vector<uint8_t> text;
        std::string error;
        if (!files.empty() && core::ReadWholeFile(directory + L"\\asset.json", text) &&
            !core::ParseJson(reinterpret_cast<const char*>(text.data()), text.size(), manifest,
                             error)) {
            core::Log("asset.json: %s", error.c_str());
        }
        const core::JsonValue* settings = manifest.Find("textures");
        std::vector<std::string> listed;
        if (settings) {
            for (const auto& member : settings->Members()) {
                listed.push_back(member.first);
            }
        }
        for (const std::wstring& name : LoosePngOrder(files, listed)) {
            const std::wstring stem = name.substr(0, name.size() - 4);
            const std::string textureName = core::Narrow(stem);
            ImageFile file;
            file.path = directory + L"\\" + name;
            if (!Known(textureName) && core::ReadWholeFile(file.path, file.bytes)) {
                const std::wstring dds = directory + L"\\" + stem + L".dds";
                file.hasDds = core::FileExists(dds) && core::ReadWholeFile(dds, file.dds);
                Add(textureName, file,
                    LooseUse(settings ? settings->Find(textureName.c_str()) : nullptr));
            }
        }
    }

    std::vector<uint8_t> Finish(const char* what) const {
        std::vector<uint8_t> file = WriteTxd(textures_);
        LARGE_INTEGER end = {};
        LARGE_INTEGER frequency = {};
        QueryPerformanceCounter(&end);
        QueryPerformanceFrequency(&frequency);
        const double milliseconds =
            1000.0 * static_cast<double>(end.QuadPart - start_.QuadPart) /
            static_cast<double>(frequency.QuadPart);
        core::Log("%s: %u textures, %d from their DDS, %d from the cache, %d compressed, "
                  "%d uncompressed, %.1f ms",
                  what, static_cast<unsigned>(textures_.size()), counters_.carried,
                  counters_.hits, counters_.encoded, counters_.uncompressed, milliseconds);
        return file;
    }

private:
    // Where a name of the dictionary came from: the glb that added it and
    // the file a uri or loose PNG named.
    struct Origin {
        size_t part = 0;
        std::wstring path;
    };

    // A name an earlier glb of a shared dictionary added; the engine looks
    // textures up without regard to case.
    bool Known(const std::string& name) const {
        const auto found = names_.find(LowerName(name));
        return found != names_.end() && found->second.part != part_;
    }

    static std::string LowerName(std::string name) {
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name;
    }

    // Whether a texture of the name and file joins the dictionary. A name
    // holds at most game::kMaxTextureName characters. Of two textures of one
    // name from the same glb the later replaces the earlier (format.md 13.1),
    // as the game finds the texture of a name read last; the same file again
    // (a loose PNG a uri image names) is the same texture.
    bool Admits(const std::string& name, const std::wstring& path) const {
        if (name.empty() || name.size() > game::kMaxTextureName) {
            core::Log("texture name %s: empty or longer than %u characters; left out",
                      name.c_str(), static_cast<unsigned>(game::kMaxTextureName));
            return false;
        }
        const auto found = names_.find(LowerName(name));
        return found == names_.end() ||
               (found->second.part == part_ &&
                (path.empty() || _wcsicmp(found->second.path.c_str(), path.c_str()) != 0));
    }

    void Insert(NativeTexture texture, const std::wstring& path) {
        const std::string key = LowerName(texture.name);
        if (names_.count(key) != 0) {
            core::Log("texture name %s: a later texture of the name replaces the earlier one",
                      texture.name.c_str());
            textures_.erase(std::find_if(textures_.begin(), textures_.end(),
                                         [&key](const NativeTexture& held) {
                                             return LowerName(held.name) == key;
                                         }));
        }
        names_[key] = {part_, path};
        textures_.push_back(std::move(texture));
    }

    void Add(const std::string& name, const ImageFile& file, const ImageUse& use) {
        NativeTexture texture;
        if (!Admits(name, file.path)) {
            return;
        }
        if (!BuildRaster(file.bytes, file.Dds(), use.hint.compression, use.hint.mipmaps, texture,
                         counters_, ContentOf(use.hint))) {
            core::Log("texture %s: the image cannot be decoded", name.c_str());
            return;
        }
        texture.name = name;
        texture.filterAddressing = FilterAddressing(use);
        Insert(std::move(texture), file.path);
    }

    void AddWhite(const std::string& name) {
        if (!Admits(name, std::wstring())) {
            return;
        }
        RgbaImage white;
        white.width = kWhiteSize;
        white.height = kWhiteSize;
        white.pixels.assign(kWhiteSize * kWhiteSize * 4, kWhite);
        NativeTexture texture = UncompressedTexture({white});
        texture.name = name;
        texture.filterAddressing = FilterAddressing(ImageUse{});
        Insert(std::move(texture), std::wstring());
    }

    const model::GltfDocument* document_;
    const DictionarySource* source_;
    std::vector<ImageUse> uses_;
    std::map<std::string, Origin> names_;
    std::vector<NativeTexture> textures_;
    CacheCounters counters_;
    LARGE_INTEGER start_ = {};
    // The glb being added, counted from 0.
    size_t part_ = 0;
};

}  // namespace

std::vector<uint8_t> BuildDictionary(const model::GltfDocument& document,
                                     const DictionarySource& source) {
    return BuildOwnedDictionary(document, source, {});
}

std::vector<uint8_t> BuildOwnedDictionary(const model::GltfDocument& document,
                                          const DictionarySource& source,
                                          const std::vector<DictionaryPart>& members) {
    Builder builder(document, source);
    builder.AddImages();
    builder.AddCopies();
    builder.AddLoosePngs();
    for (const DictionaryPart& member : members) {
        builder.Bind(*member.document, member.source);
        builder.AddImages();
        builder.AddExtrasUris();
        builder.AddLoosePngs();
    }
    return builder.Finish(members.empty() ? "model dictionary" : "shared model dictionary");
}

std::vector<uint8_t> BuildImageDictionary(const model::GltfDocument& document,
                                          const cgltf_image& image,
                                          const DictionarySource& source) {
    Builder builder(document, source);
    builder.AddImage(model::ImageTextureName(&image), image);
    return builder.Finish("paintjob dictionary");
}

std::vector<uint8_t> BuildSharedDictionary(const std::vector<DictionaryPart>& parts) {
    if (parts.empty()) {
        return {};
    }
    Builder builder(*parts.front().document, parts.front().source);
    for (const DictionaryPart& part : parts) {
        builder.Bind(*part.document, part.source);
        builder.AddImages();
        builder.AddExtrasUris();
        builder.AddLoosePngs();
    }
    return builder.Finish("shared dictionary");
}

}  // namespace texture
