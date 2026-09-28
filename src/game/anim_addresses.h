#pragma once

#include "core/patch.h"
#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Animation manager addresses of GTA San Andreas 1.0 US (companion of
// game/addresses.h). Each pattern's first form is the original entry; the
// jump form accepts a plugin loaded earlier, which MinHook chains through.
namespace game {

using core::PatternSite;

// CAnimManager::LoadAnimFile(RwStream*, bool loadCompressed, const char
// (*uncompressedAnims)[32]): reads one ANP3 or ANPK package into its block.
// push ebp; mov ebp,esp; and esp,-8; push -1; push <handler>
inline constexpr PatternSite kLoadAnimFile = {"CAnimManager::LoadAnimFile", 0x4D47F0,
                                              "55 8B EC 83 E4 F8 6A FF 68|E9 ?? ?? ?? ??"};
// CStreaming::ConvertBufferToObject(uint8* buffer, int32 streamingId): sub
// esp,20h; mov ecx,[esp+24h]; push ebx
inline constexpr PatternSite kConvertBufferToObject = {
    "CStreaming::ConvertBufferToObject", 0x40C6B0, "83 EC 20 8B 4C 24 24 53|E9 ?? ?? ?? ??"};
// CAnimManager::RegisterAnimBlock(const char*): returns the block index,
// adding a block for a new name. push esi; push edi; mov edi,[esp+0Ch]
inline constexpr PatternSite kRegisterAnimBlock = {"CAnimManager::RegisterAnimBlock", 0x4D3E50,
                                                   "56 57 8B 7C 24 0C 57 E8|E9 ?? ?? ?? ??"};
// CAnimManager::RemoveLastAnimFile(): unloads the block added last, as the
// cutscene manager does with a cutscene's animations. mov ecx,[ms_numAnimBlocks]
inline constexpr PatternSite kRemoveLastAnimFile = {
    "CAnimManager::RemoveLastAnimFile", 0x4D3ED0, "8B 0D 30 EA B4 00 49|E9 ?? ?? ?? ??"};
// RwStreamRead(RwStream*, void* buffer, uint32 length): returns the bytes
// read. sub esp,8; push ebx; mov ebx,[esp+10h]
inline constexpr PatternSite kRwStreamRead = {"RwStreamRead", 0x7EC9D0,
                                              "83 EC 08 53 8B 5C 24 10|E9 ?? ?? ?? ??"};

// CAnimManager::ms_aAnimations: CAnimBlendHierarchy of 0x18 bytes: uint32
// name hash, CAnimBlendSequence* sequences, uint16 sequence count, bool
// compressed, bool keep compressed, int32 block, float total time.
constexpr uintptr_t kAnimations = 0xB4EA40;
constexpr size_t kAnimationSize = 0x18;
constexpr size_t kAnimationSequences = 0x04;
constexpr size_t kAnimationSequenceCount = 0x08;
constexpr size_t kAnimationCompressed = 0x0A;
constexpr size_t kAnimationKeepCompressed = 0x0B;
constexpr size_t kAnimationBlock = 0x0C;
constexpr size_t kAnimationTotalTime = 0x10;
// CAnimBlendSequence of 0xC bytes: the name hash, whose low 16 bits hold the
// bone tag when flag 0x10 is set; uint8 flags (1 rotation, 2 translation, 4
// compressed, 8 external frame memory, 0x10 bone tag), int16 key count and
// the key frames.
constexpr size_t kSequenceSize = 0x0C;
constexpr size_t kSequenceFlags = 0x04;
constexpr size_t kSequenceFrameCount = 0x06;
constexpr size_t kSequenceFrames = 0x08;
constexpr uint8_t kSequenceRotation = 0x01;
constexpr uint8_t kSequenceTranslation = 0x02;
constexpr uint8_t kSequenceCompressed = 0x04;
constexpr uint8_t kSequenceBoneTag = 0x10;
// Key frame sizes: rotation and time, plus a translation, in floats or in
// 16-bit values.
constexpr size_t kFrameSize = 0x14;
constexpr size_t kFrameTranslationSize = 0x20;
constexpr size_t kCompressedFrameSize = 0x0A;
constexpr size_t kCompressedFrameTranslationSize = 0x10;

// CAnimManager::ms_aAnimBlocks[180] of 0x20 bytes: char name[16], bool
// loaded, int16 references, int32 first animation, uint32 animation count;
// and ms_numAnimBlocks. Block i streams as resource kIfpBase + i.
constexpr uintptr_t kAnimBlocks = 0xB5D4A0;
constexpr size_t kAnimBlockSize = 0x20;
constexpr int32_t kAnimBlockCount = 180;
constexpr size_t kAnimBlockNameSize = 16;
constexpr size_t kAnimBlockLoaded = 0x10;
constexpr size_t kAnimBlockReferences = 0x12;
constexpr size_t kAnimBlockFirstAnimation = 0x14;
constexpr size_t kAnimBlockAnimationCount = 0x18;
constexpr uintptr_t kNumAnimBlocks = 0xB4EA30;

// CAnimManager::LoadAnimFiles: call RwStreamOpen(rwSTREAMFILENAME,
// rwSTREAMREAD, "ANIM\PED.IFP"); the stream goes to LoadAnimFile, then to
// RwStreamClose(stream, nullptr).
inline constexpr auto kPedIfpStreamOpen =
    core::Site("CAnimManager::LoadAnimFiles: call RwStreamOpen", 0x4D565A, "\xE8\x91\x78\x31\x00");

}  // namespace game
