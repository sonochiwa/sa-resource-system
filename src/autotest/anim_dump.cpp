#include "autotest/anim_dump.h"

#include "anim/anim_blocks.h"
#include "core/log.h"
#include "game/anim_addresses.h"

#include <cstdint>

namespace autotest {
namespace {

// FNV-1a, 32 bits.
uint32_t Hash(const uint8_t* data, size_t size) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < size; ++i) {
        hash = (hash ^ data[i]) * 16777619u;
    }
    return hash;
}

template <typename T>
T Read(uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

size_t FrameSize(uint8_t flags) {
    const bool translation = (flags & game::kSequenceTranslation) != 0;
    if ((flags & game::kSequenceCompressed) != 0) {
        return translation ? game::kCompressedFrameTranslationSize : game::kCompressedFrameSize;
    }
    return translation ? game::kFrameTranslationSize : game::kFrameSize;
}

// A tagged sequence prints only its tag: the tag overwrites the low half of
// the name hash and the game never reads the rest. The flag of external
// frame memory is left out: it tells which package format allocated the
// keys, not what they are.
void DumpSequence(uintptr_t sequence, uint16_t index) {
    const uint8_t flags = Read<uint8_t>(sequence + game::kSequenceFlags);
    const uint16_t count = Read<uint16_t>(sequence + game::kSequenceFrameCount);
    const auto* frames = Read<const uint8_t*>(sequence + game::kSequenceFrames);
    const uint32_t hash = frames ? Hash(frames, count * FrameSize(flags)) : 0;
    const uint32_t binding = Read<uint32_t>(sequence);
    const uint8_t shown = flags & (game::kSequenceBoneTag | game::kSequenceCompressed |
                                   game::kSequenceTranslation | game::kSequenceRotation);
    if ((flags & game::kSequenceBoneTag) != 0) {
        core::Log("anim:   seq %u tag %d flags %02X keys %u data %08X", index,
                  static_cast<int16_t>(binding & 0xFFFF), shown, count, hash);
    } else {
        core::Log("anim:   seq %u name %08X flags %02X keys %u data %08X", index, binding, shown,
                  count, hash);
    }
}

void DumpHierarchy(uintptr_t hierarchy, uint32_t index) {
    const uint16_t count = Read<uint16_t>(hierarchy + game::kAnimationSequenceCount);
    core::Log("anim:  clip %u hash %08X seqs %u compressed %u keep %u total %.9g", index,
              Read<uint32_t>(hierarchy), count,
              Read<uint8_t>(hierarchy + game::kAnimationCompressed),
              Read<uint8_t>(hierarchy + game::kAnimationKeepCompressed),
              Read<float>(hierarchy + game::kAnimationTotalTime));
    const uintptr_t sequences = Read<uintptr_t>(hierarchy + game::kAnimationSequences);
    for (uint16_t i = 0; sequences && i < count; ++i) {
        DumpSequence(sequences + i * game::kSequenceSize, i);
    }
}

}  // namespace

void DumpAnimationBlock(const char* name) {
    const int32_t index = anim::FindBlockIndex(name);
    if (index < 0) {
        core::Log("anim: block %s: not found after loading", name);
        return;
    }
    const uintptr_t block = game::kAnimBlocks + index * game::kAnimBlockSize;
    const int32_t first = Read<int32_t>(block + game::kAnimBlockFirstAnimation);
    const uint32_t count = Read<uint32_t>(block + game::kAnimBlockAnimationCount);
    core::Log("anim: block %s index %d loaded %u clips %u", name, index,
              Read<uint8_t>(block + game::kAnimBlockLoaded), count);
    for (uint32_t i = 0; i < count; ++i) {
        DumpHierarchy(game::kAnimations + (first + i) * game::kAnimationSize, i);
    }
    core::Log("anim: block %s end", name);
}

}  // namespace autotest
