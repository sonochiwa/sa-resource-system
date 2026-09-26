#include "game/dff_collision.h"

#include "core/log.h"
#include "game/game_api.h"
#include "game/rw_api.h"

namespace game {
namespace {

constexpr uint32_t kChunkHeaderSize = 12;

// Scans the chunks of the clump extension for the collision plugin.
bool ReadFromExtension(RwStream* stream, uint32_t length, void* modelInfo) {
    uint32_t consumed = 0;
    while (consumed + kChunkHeaderSize <= length) {
        RwChunkHeaderInfo header = {};
        if (!RwStreamReadChunkHeaderInfo(stream, &header)) {
            return false;
        }
        consumed += kChunkHeaderSize;
        if (header.type == kChunkCollisionPlugin) {
            ReadVehicleCollision(modelInfo, stream->memoryBlock + stream->memoryPosition,
                                 header.length);
            return RwStreamSkip(stream, header.length) != nullptr;
        }
        if (header.length > length - consumed || !RwStreamSkip(stream, header.length)) {
            return false;
        }
        consumed += header.length;
    }
    return false;
}

}  // namespace

bool ReadDffCollision(RwStream* stream, void* modelInfo) {
    uint32_t clumpLength = 0;
    if (!RwStreamFindChunk(stream, kChunkClump, &clumpLength, nullptr)) {
        core::Log("the DFF has no clump");
        return false;
    }

    // Clump children: struct, frame list, geometry list, atomics, lights,
    // then the extension that holds the plugin chunks.
    uint32_t consumed = 0;
    while (consumed + kChunkHeaderSize <= clumpLength) {
        RwChunkHeaderInfo header = {};
        if (!RwStreamReadChunkHeaderInfo(stream, &header)) {
            break;
        }
        consumed += kChunkHeaderSize;
        if (header.length > clumpLength - consumed) {
            break;
        }
        if (header.type == kChunkExtension) {
            if (ReadFromExtension(stream, header.length, modelInfo)) {
                return true;
            }
            break;
        }
        if (!RwStreamSkip(stream, header.length)) {
            break;
        }
        consumed += header.length;
    }
    core::Log("the DFF has no collision chunk");
    return false;
}

bool MarkStream(const RwStream* stream, StreamMark& mark) {
    if (stream->type != kStreamMemory) {
        return false;
    }
    mark.position = stream->position;
    mark.memoryPosition = stream->memoryPosition;
    return true;
}

void RewindStream(RwStream* stream, const StreamMark& mark) {
    stream->position = mark.position;
    stream->memoryPosition = mark.memoryPosition;
}

}  // namespace game
