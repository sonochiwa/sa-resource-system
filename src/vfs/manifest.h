#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace vfs {

// The part of asset.json the loader reads in this stage.
struct Manifest {
    std::string type;
    int32_t legacyId = -1;
    std::string vehicleType;
    // The glb file name; empty for the default <asset name>.glb.
    std::string model;
    // Colour combinations of palette indices, two or four each.
    std::vector<std::vector<int>> colors;
};

// Parses an asset.json file. Rejects files that are not JSON, lack
// formatVersion 1 or a type.
bool ReadManifest(const std::wstring& path, Manifest& manifest);

}  // namespace vfs
