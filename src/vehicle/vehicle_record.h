#pragma once

#include "model/clump_record.h"
#include "model/gltf_document.h"
#include "vehicle/vehicle_classes.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// A vehicle planned from its glb: the clump record, the COL3 collision file
// and the number of paintjob variants. The cooked file of a vehicle model
// holds this record.
namespace vehicle {

struct VehicleRecord {
    model::ClumpRecord clump;
    std::vector<uint8_t> collision;
    uint32_t paintjobs = 0;
};

// Lays out the frames, meshes, materials, 2dfx and collision (format.md 5).
bool PlanVehicleRecord(const model::GltfDocument& document, VehicleClass vehicleClass,
                       const std::string& modelName, VehicleRecord& record, std::string& error);

std::vector<uint8_t> WriteVehicleRecord(const VehicleRecord& record);
bool ReadVehicleRecord(const uint8_t* data, size_t size, VehicleRecord& record);

}  // namespace vehicle
