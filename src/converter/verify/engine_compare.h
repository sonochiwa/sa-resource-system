#pragma once

#include "converter/verify/engine_state.h"
#include "converter/verify/state_compare.h"
#include "vehicle/vehicle_classes.h"

#include <filesystem>
#include <string>

namespace verify {

// Compares the clump the loader builds from the glb with the clump the DFF
// gives RenderWare, exactly: the frames the engine keeps, their sibling order,
// parents and matrix bits, the atomic order and the frame each atomic ends
// on, and per atomic the vertex bits, the mesh header (strips or lists, mesh
// order, indices), the material list order and the skin. Frames pair as the
// engine finds them: joints by bone ID, vehicle frames as
// CVehicleModelInfo::SetClump does (vehicle_setup.h), other frames by name.
// Atomic objects compare their model and damaged atomics only, as the engine
// gives them frames of its own. Each difference is one line in the report;
// vehicleClass is read for vehicles only.
void CompareEngineClumps(const EngineClump& reference, const EngineClump& converted,
                         LoaderLayout layout, vehicle::VehicleClass vehicleClass,
                         CompareReport& report);

// Plans the glb with the loader's code and compares it with the DFF.
void CompareEngine(const convert::SourceModel& model, const std::filesystem::path& glbPath,
                   LoaderLayout layout, const std::string& modelName,
                   const std::string& vehicleType, CompareReport& report);

}
