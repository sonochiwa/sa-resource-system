#pragma once

// Debug autotest of the model-less texture dictionaries, selected by
// RESOURCESYSTEM_AUTOTEST=texture-sets. Dumps the engine slots the game
// filled while starting (fonts, HUD, particles, effects, ...), then loads
// and dumps every TXD file under models\ and models\txd\ through
// CTxdStore::LoadTxd, the TEXDICTION ones also through
// CFileLoader::LoadTexDictionary, and every radar tile through the
// streaming code. Run once with RESOURCESYSTEM_VANILLA=1 and once without,
// the two logs hold the vanilla and the folder-built dictionaries.
namespace autotest {

constexpr wchar_t kTextureSetsTest[] = L"texture-sets";

// Runs on the game thread in the first frame of the new game.
void DumpTextureSets();

}  // namespace autotest
