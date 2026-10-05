#include "converter/verify/loader_effects.h"

#include "model/transform.h"
#include "object/object_effects.h"
#include "vehicle/vehicle_effects.h"

#include <cstdint>
#include <vector>

namespace verify {

namespace {

model::Mat4 At(const std::array<float, 3>& position) {
    model::Mat4 world = model::Identity();
    world.m[12] = position[0];
    world.m[13] = position[1];
    world.m[14] = position[2];
    return world;
}

bool ReadBack(const std::vector<uint8_t>& stream, formats::Effect2d& effect,
              std::string& error) {
    std::vector<formats::Effect2d> effects;
    if (stream.empty()) {
        error = "the loader writes no 2dfx entry for the node";
        return false;
    }
    const formats::ParseStatus status =
        formats::ParseEffects2d(formats::ByteSpan{stream.data(), stream.size()}, effects);
    if (!status.Ok() || effects.size() != 1) {
        error = "the loader's 2dfx entry does not parse: " + status.message;
        return false;
    }
    effect = effects.front();
    return true;
}

}

bool ObjectLoaderEffect(const cgltf_node* node, const std::array<float, 3>& position,
                        formats::Effect2d& effect, std::string& error) {
    return ReadBack(object::BuildEffectStream({object::DataNode{node, At(position), 0}}), effect,
                    error);
}

bool VehicleLoaderEffect(const cgltf_node* node, const std::array<float, 3>& position,
                         formats::Effect2d& effect, std::string& error) {
    vehicle::VehicleTree tree;
    tree.effects.push_back(vehicle::DataNode{node, At(position)});
    return ReadBack(vehicle::BuildEffectStream(tree), effect, error);
}

}
