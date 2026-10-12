#pragma once

#include "core/pattern_hook.h"

#include <cstdint>
#include <cstddef>

// The texture dictionaries the game loads by file path (companion of
// game/addresses.h). Each pattern's first form is the original entry; "E9 ??
// ?? ?? ??" accepts the jump of a plugin loaded earlier, which MinHook chains
// through.
namespace game {

// CFileMgr keeps this directory even when its _chdir fails because the
// original asset folder no longer exists. SetDir copies the root here.
inline constexpr uintptr_t kFileMgrDirectory = 0xB71A60;
inline constexpr size_t kFileMgrDirectorySize = 128;
inline constexpr core::PatternSite kFileMgrSetDir = {
    "CFileMgr::SetDir", 0x5387D0, "33 C0 8A 88 E0 1A B7 00 88 88 60 1A B7 00"};

// CTxdStore::LoadTxd(int32 index, const char* path): mov eax,[esp+8]; nop,
// then a jump into the relocated Hoodlum body, which opens the file and
// calls CTxdStore::LoadTxd(int32, RwStream*). Fonts, button glyphs, HUD,
// particles, effects, grass, menus, loading screens and script sprites.
inline constexpr core::PatternSite kLoadTxdFile = {"CTxdStore::LoadTxd(int32, const char*)",
                                                   0x7320B0, "8B 44 24 08 90 E9|E9 ?? ?? ?? ??"};
// CFileLoader::LoadTexDictionary(const char* path): mov eax,[esp+4]; push
// esi; push edi; push eax; push 1; push 2 (RwStreamOpen). The TEXDICTION
// lines of the level files.
inline constexpr core::PatternSite kLoadTexDictionary = {
    "CFileLoader::LoadTexDictionary", 0x5B3860, "8B 44 24 04 56 57 50 6A 01|E9 ?? ?? ?? ??"};
// RwTexDictionaryGtaStreamRead(RwStream*): the dictionary reader of both
// loaders above (sub esp,0Ch; push edi; mov edi,[esp+14h]).
inline constexpr core::PatternSite kTexDictionaryGtaStreamRead = {
    "RwTexDictionaryGtaStreamRead", 0x730FC0, "83 EC 0C 57 8B 7C 24 14"};

// Debug autotest only: slots it loads dictionaries into and releases.
// CTxdStore::RemoveTxdSlot(int32): mov ecx,[CTxdStore::ms_pTxdPool]
inline constexpr core::PatternSite kRemoveTxdSlot = {"CTxdStore::RemoveTxdSlot", 0x731CD0,
                                                     "8B 0D 0C 80 C8 00 8B 41 04 53 56"};
// RwTexDictionaryDestroy(RwTexDictionary*): mov eax,[texDictionaryModule]
inline constexpr core::PatternSite kTexDictionaryDestroy = {"RwTexDictionaryDestroy", 0x7F36A0,
                                                            "A1 4C 7B C9 00 8B 0D 24 7B C9 00"};

// rwID_TEXDICTIONARY, the chunk a TXD file starts with.
constexpr uint32_t kChunkTexDictionary = 0x16;

}  // namespace game
