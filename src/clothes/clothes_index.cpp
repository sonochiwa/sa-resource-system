#include "clothes/clothes_index.h"

#include "clothes/clothes_keys.h"
#include "core/log.h"

#include <cstring>

namespace clothes {
namespace {

constexpr char kPngSuffix[] = ".png";
constexpr size_t kPngSuffixLength = sizeof(kPngSuffix) - 1;

// The stem of a PNG file directly inside the textures directory, or empty.
std::string TextureName(const std::string& path) {
    const size_t start = sizeof(kTexturesDirectory);
    if (path.size() <= start + kPngSuffixLength ||
        path.find('/', start) != std::string::npos ||
        _stricmp(path.c_str() + path.size() - kPngSuffixLength, kPngSuffix) != 0) {
        return std::string();
    }
    return path.substr(start, path.size() - kPngSuffixLength - start);
}

template <typename Describe>
void Add(std::map<uint32_t, ClothesFile>& files, uint32_t key, ClothesFile file,
         Describe&& describe) {
    const auto [found, inserted] = files.emplace(key, std::move(file));
    if (!inserted) {
        core::Log("clothes: %s and %s have the same key; %s is used", found->second.path.c_str(),
                  describe().c_str(), found->second.path.c_str());
    }
}

}  // namespace

void ClothesIndex::Build(const registry::Content& content) {
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (asset.type != registry::AssetType::kClothing || asset.glbPath.empty()) {
            continue;
        }
        ClothesFile file{asset.modelName, asset.path, asset.glbPath, asset.glbSize};
        Add(models_, ModelFileKey(asset.modelName), std::move(file), [&] { return asset.path; });
    }
    for (const vfs::FileEntry* entry : content.files.LooseFilesUnder(kTexturesDirectory)) {
        const std::string name = TextureName(entry->path);
        if (name.empty()) {
            continue;
        }
        ClothesFile file{name, entry->path, entry->physical, entry->size};
        Add(textures_, TextureFileKey(name), std::move(file), [&] { return entry->path; });
    }
}

const ClothesFile* ClothesIndex::FindModel(uint32_t fileKey) const {
    const auto found = models_.find(fileKey);
    return found != models_.end() ? &found->second : nullptr;
}

const ClothesFile* ClothesIndex::FindTexture(uint32_t fileKey) const {
    const auto found = textures_.find(fileKey);
    return found != textures_.end() ? &found->second : nullptr;
}

}  // namespace clothes
