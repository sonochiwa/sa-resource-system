#pragma once

#include "registry/content_scan.h"

#include <cstdint>
#include <map>
#include <string>

// The clothes the content provides, by the key the clothes builder looks
// them up with: clothing assets (clothes/models/<item>) and PNG files of
// clothes/textures, the highest layer's copy of each.
namespace clothes {

constexpr char kTexturesDirectory[] = "clothes/textures";

struct ClothesFile {
    std::string name;
    std::string path;
    std::wstring physical;
    uint64_t size = 0;
};

class ClothesIndex {
public:
    void Build(const registry::Content& content);

    // By the builder's key of <name>.DFF or <name>.TXD; nullptr when the
    // content has no such item or texture.
    const ClothesFile* FindModel(uint32_t fileKey) const;
    const ClothesFile* FindTexture(uint32_t fileKey) const;

    size_t ModelCount() const { return models_.size(); }
    size_t TextureCount() const { return textures_.size(); }

private:
    std::map<uint32_t, ClothesFile> models_;
    std::map<uint32_t, ClothesFile> textures_;
};

}  // namespace clothes
