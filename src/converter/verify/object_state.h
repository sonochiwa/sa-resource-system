#pragma once

#include "converter/verify/model_state.h"

#include <cstdint>
#include <string>
#include <vector>

// What the loader makes of a world object or weapon, described the same way
// for the vanilla DFF, COL and TXD data and for a glb read back. Frames and
// geometry reuse the vehicle description; 2dfx entries, breakable fragment
// meshes and UV animations are kept as canonical text, one line per item,
// with floats written so that equal lines mean bit-identical values.
namespace verify {

struct ObjectState {
    ModelState model;
    // Every 2dfx entry in the order the engine stores them.
    std::vector<std::string> effects;
    // Breakable fragment meshes: the owner ("main" or "damaged"), the
    // position rule and one line per triangle with its corners and material.
    std::vector<std::string> breakables;
    // "<geometry>/<material>: slot name duration keys" per UV animation.
    std::vector<std::string> uvAnimations;
    // Materials marked as the graffiti tag layer, as "<geometry>/<material key>".
    std::vector<std::string> tagLayers;
};

// A float written with enough digits to read back the same value.
std::string ExactNumber(float value);

}
