#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/vehicle_roles.h"

#include <string>
#include <vector>

namespace convert {

// What one vanilla frame becomes in the glb.
struct FramePlan {
    PartRole part;
    bool root = false;
    // A mesh frame ("wheel" under a wheel pivot) at identity whose atomic
    // moves onto the pivot node; the frame gets no node of its own.
    bool mergedIntoPivot = false;
    // Below a damageable pivot or the main wheel: the engine collapses the
    // frame into the pivot and discards its transform, so the node is written
    // at identity.
    bool collapsed = false;
    // Frame of the nearest ancestor with a role (the part it belongs to), or -1.
    int partFrame = -1;
    // glTF node name.
    std::string nodeName;
};

// Plans every frame of a vehicle DFF. Notes collect conversions that change
// the vanilla structure, one line each.
bool PlanFrames(const SourceModel& model, VehicleClass vehicleClass, const std::string& modelName,
                std::vector<FramePlan>& plans, std::vector<std::string>& notes,
                std::string& error);

// Child frame indices of every frame, in stream order.
std::vector<std::vector<int>> FrameChildren(const SourceModel& model);

// The atomic attached to each frame, or -1.
std::vector<int> FrameAtomics(const SourceModel& model);


}
