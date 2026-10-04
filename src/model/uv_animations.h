#pragma once

#include "game/rw_types.h"
#include "model/gltf_document.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace model {

// RpUVAnim slots of a material.
constexpr size_t kUvAnimationSlots = 8;

// The animation of one slot: the RtAnimAnimation stream, or for an entry
// with a name and no keys (format.md 6.4) that name, which gets the engine's
// placeholder as a DFF's name its dictionary lacks does. Both empty leave the
// slot unset.
struct UvAnimationSlot {
    std::vector<uint8_t> stream;
    std::string placeholder;
};
using UvAnimationSlots = std::vector<UvAnimationSlot>;

// The uvAnimations of a glTF material (format.md 6.4) as the streams the
// game's reader takes: each entry becomes an animation with parameter key
// frames (the six stored values of each key, as vanilla dictionaries hold
// them) for its slot, the stored one or else its position; a slot keeps its
// first animation, as the plugin plays one per slot. The node count
// is the number of opening keys at time 0; each later key follows the key
// one node count earlier. Empty for a material without animations.
UvAnimationSlots UvAnimationStreams(const cgltf_material* material);

// Plays the streams on the RpMaterial and gives it the MatFX UV transform
// effect that applies them, unless it has the dual texture with the UV
// transform already. True when an animation was attached, so the atomic
// needs MatFX. Callable after game::VerifyObjectSites() succeeded.
bool AttachUvAnimations(const UvAnimationSlots& slots, game::RpMaterial* target);

}  // namespace model
