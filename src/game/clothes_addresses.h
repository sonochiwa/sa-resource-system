#pragma once

#include "core/patch.h"
#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Clothes builder addresses of GTA San Andreas 1.0 US (companion of
// game/addresses.h).
namespace game {

// CDirectory::FindItem(uint32 key, uint32& offset, uint32& size), __thiscall:
// push ebx; push ebp; push esi; mov esi,ecx; mov eax,[esi+8]. Its only
// callers are CClothesBuilder::RequestGeometry, RequestTexture and the copy
// of RequestGeometry inlined in ConstructGeometryArray, all on the builder's
// player.img directory.
inline constexpr core::PatternSite kDirectoryFindItem = {
    "CDirectory::FindItem", 0x5324D0, "53 55 56 8B F1 8B 46 08|E9 ?? ?? ?? ??"};
// CStreaming::RequestFile(int32 id, int32 offset, uint32 size, int32 image,
// int32 flags): a jump into the relocated Hoodlum body. Called only by the
// three sites above, right after FindItem.
inline constexpr core::PatternSite kRequestFile = {"CStreaming::RequestFile", 0x40A080,
                                                   "E9 ?? ?? ?? ??"};
// The builder's CDirectory of models\player.img, which FindItem runs on.
constexpr uintptr_t kPlayerImgDirectory = 0xBC12C0;
// CClothesBuilder::LoadCdDirectory: call CDirectory::ReadDirFile on that
// directory with "MODELS\PLAYER.IMG" (__thiscall, one argument).
inline constexpr auto kReadPlayerImgDirectory = core::Site(
    "CClothesBuilder::LoadCdDirectory: call ReadDirFile", 0x5A41AE, "\xE8\x9D\xE1\xF8\xFF");
// The same directory read, inlined in CClothesBuilder::CreateSkinnedClump,
// which every rebuild of the player runs.
inline constexpr auto kReadPlayerImgDirectoryInBuild = core::Site(
    "CClothesBuilder::CreateSkinnedClump: call ReadDirFile", 0x5A6A01, "\xE8\x4A\xB9\xF8\xFF");
// CClothes::Init: call CStreaming::AddImageToList("MODELS\PLAYER.IMG", false),
// which opens the archive; the result becomes CClothes::ms_clothesImageId.
inline constexpr auto kAddPlayerImage =
    core::Site("CClothes::Init: call AddImageToList", 0x5A8108, "\xE8\x03\xF5\xE5\xFF");
// CClothes::ms_clothesImageId: the streaming image of player.img.
constexpr uintptr_t kClothesImageId = 0xBC12F8;
// CKeyGen::keyTable, read by CKeyGen::GetUppercaseKey (0x53CF30).
constexpr uintptr_t kKeyTable = 0x8CD068;
// MODEL_CLOTHES01_ID384 to 393: the slots RequestGeometry loads items into.
constexpr int32_t kFirstClothesModel = 384;
constexpr int32_t kLastClothesModel = 393;

// Debug autotest only; verified when the clothes test starts.
// CClothes::RebuildPlayer(CPlayerPed*, bool ignoreFatAndMuscle): push esi;
// mov esi,[esp+8]; mov eax,[esi+18h]
inline constexpr core::PatternSite kRebuildPlayer = {"CClothes::RebuildPlayer", 0x5A82C0,
                                                     "56 8B 74 24 08 8B 46 18|E9 ?? ?? ?? ??"};
// CStats::SetStatValue(uint16 stat, float value): fld [esp+8]; push esi
inline constexpr core::PatternSite kSetStatValue = {"CStats::SetStatValue", 0x55A070,
                                                    "D9 44 24 08 56 66 8B 74 24 08"};
// CClothesBuilder::ConstructTextures(dictionary, textureKeys, normal, fat, muscle).
inline constexpr core::PatternSite kConstructClothesTextures = {
    "CClothesBuilder::ConstructTextures", 0x5A6040,
    "83 EC 10 53 55 8B 6C 24 20 8B 45 10|E9 ?? ?? ?? ??"};
// CClothesBuilder::BlendTextures(dst, fat, muscle, normalRatio, fatRatio, muscleRatio, colours).
inline constexpr core::PatternSite kBlendClothesTextures = {
    "CClothesBuilder::BlendTextures", 0x5A59C0,
    "83 EC 14 8B 4C 24 20 8B 54 24 18|E9 ?? ?? ?? ??"};
// CPed::m_pPlayerData, CPlayerPedData::m_pPedClothesDesc, and in
// CPedClothesDesc the uint32 model keys[10], texture keys[18] and the fat and
// muscle stats.
constexpr size_t kPedPlayerData = 0x480;
constexpr size_t kPlayerDataClothes = 0x04;
constexpr size_t kClothesModelKeys = 0x00;
constexpr size_t kClothesTextureKeys = 0x28;
constexpr size_t kClothesModelParts = 10;
constexpr size_t kClothesTextureParts = 18;
// eStats STAT_FAT and STAT_MUSCLE.
constexpr uint16_t kStatFat = 21;
constexpr uint16_t kStatMuscle = 23;

}  // namespace game
