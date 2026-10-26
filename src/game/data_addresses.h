#pragma once

#include "core/pattern_hook.h"
#include "core/patch.h"

namespace game {

// CFileMgr::OpenFile(path,mode) tail-jumps to the game's CRT fopen.
// Keep its FILE* and CRT ownership; the audit may already hook that target.
inline constexpr core::PatternSite kFileMgrOpen = {
    "CFileMgr::OpenFile", 0x538900, "E9 D3 A9 2E 00|E9 ?? ?? ?? ??"};

// LoadFile opens directly through CRT, bypassing OpenFile (train tracks,
// main script and whole-file readers). Redirect only its fopen call.
inline constexpr auto kFileMgrLoadOpen = core::Site(
    "CFileMgr::LoadFile: fopen", 0x53889B, "\xE8\x38\xAA\x2E\x00");

}  // namespace game
