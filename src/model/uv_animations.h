#pragma once

#include "game/rw_types.h"
#include "model/gltf_document.h"

namespace model {

// Plays the uvAnimations of a glTF material (format.md 4.5) on its
// RpMaterial: each entry becomes an RpUVAnim with parameter key frames
// (the six stored values of each key, as vanilla dictionaries hold them) in
// the slot of its position, and the material gets the MatFX UV transform
// effect that applies them. The node count is the number of opening keys at
// time 0; each later key follows the key one node count earlier. True when
// an animation was attached, so the atomic needs MatFX. Callable after
// game::VerifyObjectSites() succeeded.
bool AttachUvAnimations(const cgltf_material* material, game::RpMaterial* target);

}  // namespace model
