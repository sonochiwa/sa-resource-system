#pragma once

#include <cstdint>
#include <string>

namespace vfs {

// The part of asset.json the loader reads in this stage.
struct Manifest {
    std::string type;
    int32_t legacyId = -1;
    std::string vehicleType;
};

// Parses an asset.json file. Rejects files that are not JSON, lack
// formatVersion 1 or a type.
bool ReadManifest(const std::wstring& path, Manifest& manifest);

}  // namespace vfs
