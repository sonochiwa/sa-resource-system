#pragma once

#include "converter/formats/effect2d.h"

#include <array>
#include <string>

struct cgltf_node;

// The 2dfx entry the loaders write for one effect or corona node, read back
// with the converter's 2dfx parser, so the verifier compares what the game
// gets from the glb with what it got from the DFF.
namespace verify {

// object::BuildEffectStream for a node at a position relative to the root.
bool ObjectLoaderEffect(const cgltf_node* node, const std::array<float, 3>& position,
                        formats::Effect2d& effect, std::string& error);

// vehicle::BuildEffectStream for a corona or effect node at a position
// relative to the root.
bool VehicleLoaderEffect(const cgltf_node* node, const std::array<float, 3>& position,
                         formats::Effect2d& effect, std::string& error);

}
