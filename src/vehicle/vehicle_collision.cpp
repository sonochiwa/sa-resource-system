#include "vehicle/vehicle_collision.h"

#include "collision/col_entry.h"
#include "collision/glb_collision.h"
#include "game/addresses.h"

namespace vehicle {

bool BuildCollisionFile(const model::GltfDocument& document, std::vector<uint8_t>& file,
                        std::string& error) {
    collision::Model model;
    // The chunk's name and model ID are not read: the collision plugin
    // (0x41B1D0) gives the model to the clump's model info.
    if (!collision::BuildModel(document, collision::kVehicleRules, model, error) ||
        !collision::WriteCol3(std::string(), 0, model, file, error)) {
        return false;
    }
    if (file.size() > game::kCollisionScratchSize) {
        error = "collision of " + std::to_string(file.size()) + " bytes exceeds the engine's " +
                std::to_string(game::kCollisionScratchSize);
        return false;
    }
    return true;
}

}  // namespace vehicle
