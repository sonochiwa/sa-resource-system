#include "vehicle/vehicle_effects.h"

#include "object/object_effects.h"

namespace vehicle {

std::vector<uint8_t> BuildEffectStream(const VehicleTree& tree) {
    std::vector<object::DataNode> effects;
    for (const DataNode& data : tree.effects) {
        effects.push_back({data.node, data.world, 0});
    }
    return object::BuildEffectStream(effects);
}

}  // namespace vehicle
