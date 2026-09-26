#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Minimal content lookup: vehicle assets of content\base that pin a legacy
// model ID. Layers, mods and the full registry come later.
namespace vfs {

struct VehicleAsset {
    int32_t legacyId;
    // The engine model name: the last segment of the logical path.
    std::string modelName;
    std::string vehicleType;
    std::wstring directory;
    std::wstring glbPath;
    std::vector<std::vector<int>> colors;
};

// <game>\content, the root that uri images must stay inside.
const std::wstring& ContentRoot();

// Scans <game>\content\base\vehicles\*\asset.json once, before the hooks
// are installed; the list is read-only afterwards.
void ScanBaseContent(const std::wstring& gameDirectory);

const VehicleAsset* FindVehicle(int32_t legacyId);
const std::vector<VehicleAsset>& Vehicles();

}  // namespace vfs
