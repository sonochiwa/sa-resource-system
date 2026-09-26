#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The vehicle and ped assets of the registry in the form their loaders read:
// every layer's assets after override and ID assignment.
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

struct PedAsset {
    int32_t legacyId;
    std::string modelName;
    std::wstring directory;
    std::wstring glbPath;
};

// The game directory, which holds every layer (content\base, mods and the
// zip extractions in cache); uri images must stay inside it.
const std::wstring& ContentRoot();

// nullptr until the content scan has finished.
const VehicleAsset* FindVehicle(int32_t legacyId);
const std::vector<VehicleAsset>& Vehicles();

const PedAsset* FindPed(int32_t legacyId);
const std::vector<PedAsset>& Peds();

}  // namespace vfs
