#include "clothes/clothes_index.h"

#include "clothes/clothes_keys.h"
#include "core/log.h"
#include "game/texture_types.h"

#include <algorithm>
#include <cstring>

namespace clothes {
namespace {

constexpr char kPngSuffix[] = ".png";
constexpr size_t kPngSuffixLength = sizeof(kPngSuffix) - 1;

// Splits clothes/textures/<folder>/<texture>.png; false for other files.
bool SplitTexturePath(const std::string& path, std::string& folder, std::string& texture) {
    const size_t start = sizeof(kTexturesDirectory);
    const size_t slash = path.find('/', start);
    if (slash == std::string::npos || slash == start ||
        path.find('/', slash + 1) != std::string::npos ||
        path.size() <= slash + 1 + kPngSuffixLength ||
        _stricmp(path.c_str() + path.size() - kPngSuffixLength, kPngSuffix) != 0) {
        return false;
    }
    folder = path.substr(start, slash - start);
    texture = path.substr(slash + 1, path.size() - kPngSuffixLength - slash - 1);
    return true;
}

}  // namespace

void ClothesIndex::Build(const registry::Content& content) {
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (asset.type != registry::AssetType::kClothing || asset.glbPath.empty()) {
            continue;
        }
        ClothesEntry entry;
        entry.file = {asset.modelName, asset.path, asset.glbPath, asset.glbSize};
        const auto [found, inserted] = models_.emplace(ModelFileKey(asset.modelName), entry);
        if (!inserted) {
            core::Log("clothes: %s and %s have the same key; %s is used",
                      found->second.file.path.c_str(), asset.path.c_str(),
                      found->second.file.path.c_str());
        }
    }
    std::map<std::string, std::string> folders;
    for (const vfs::FileEntry* file : content.files.LooseFilesUnder(kTexturesDirectory)) {
        std::string folder;
        std::string texture;
        if (!SplitTexturePath(file->path, folder, texture)) {
            continue;
        }
        if (texture.size() > game::kMaxTextureName) {
            core::Log("clothes: %s: texture names have at most %u characters; left out",
                      file->path.c_str(), static_cast<unsigned>(game::kMaxTextureName));
            continue;
        }
        ClothesEntry& entry = textures_[TextureFileKey(folder)];
        if (entry.textures.empty()) {
            const std::string path = file->path.substr(0, file->path.rfind('/'));
            entry.file = {folder, path, file->physical, file->size};
        } else if (_stricmp(entry.file.name.c_str(), folder.c_str()) != 0) {
            core::Log("clothes: %s and %s have the same key; %s is used", entry.file.path.c_str(),
                      file->path.c_str(), entry.file.path.c_str());
            continue;
        }
        entry.textures.push_back({texture, file->path, file->physical, file->size});
    }
    for (auto& item : textures_) {
        std::reverse(item.second.textures.begin(), item.second.textures.end());
    }
}

const ClothesEntry* ClothesIndex::FindModel(uint32_t fileKey) const {
    const auto found = models_.find(fileKey);
    return found != models_.end() ? &found->second : nullptr;
}

const ClothesEntry* ClothesIndex::FindTexture(uint32_t fileKey) const {
    const auto found = textures_.find(fileKey);
    return found != textures_.end() ? &found->second : nullptr;
}

}  // namespace clothes
