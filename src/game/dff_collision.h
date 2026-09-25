#pragma once

#include "game/rw_types.h"

namespace game {

// Finds the collision plugin chunk in the clump extension of a vehicle DFF
// and lets the game's plugin reader build the model's CColModel from it;
// frames, geometry and materials of the DFF are skipped unread. The stream
// is left after the collision chunk.
bool ReadDffCollision(RwStream* stream, void* modelInfo);

// Remembers and restores the read position of a memory stream, so a failed
// attempt can hand the stream to the original loader untouched.
struct StreamMark {
    int32_t position;
    uint32_t memoryPosition;
};
bool MarkStream(const RwStream* stream, StreamMark& mark);
void RewindStream(RwStream* stream, const StreamMark& mark);

}  // namespace game
