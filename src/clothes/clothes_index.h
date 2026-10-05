#pragma once

#include "registry/content_scan.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// The clothes the content provides, by the key the clothes builder looks
// them up with: clothing assets (clothes/models/<item>) and texture folders
// (clothes/textures/<txd>/<texture>.png), the highest layer's copy of each
// file.
namespace clothes {

constexpr char kTexturesDirectory[] = "clothes/textures";

struct ClothesFile {
    std::string name;
    std::string path;
    std::wstring physical;
    uint64_t size = 0;
};

// A clothes item's glb, or a texture folder: its PNG files in descending name
// order, the order of player.img's TXDs (torso_ripped, torso_fat, torso: the
// builder composites the first and looks the others up by name), the texture
// names the file stems; a file whose stem is longer than a texture name holds
// is left out with a log line. The folder streams as its first file.
struct ClothesEntry {
    ClothesFile file;
    std::vector<ClothesFile> textures;
};

class ClothesIndex {
public:
    void Build(const registry::Content& content);

    // By the builder's key of <name>.DFF or <name>.TXD; nullptr when the
    // content has no such item or texture.
    const ClothesEntry* FindModel(uint32_t fileKey) const;
    const ClothesEntry* FindTexture(uint32_t fileKey) const;

    size_t ModelCount() const { return models_.size(); }
    size_t TextureCount() const { return textures_.size(); }

private:
    std::map<uint32_t, ClothesEntry> models_;
    std::map<uint32_t, ClothesEntry> textures_;
};

}  // namespace clothes
