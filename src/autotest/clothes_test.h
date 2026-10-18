#pragma once

// Debug autotest of the clothes builder: RESOURCESYSTEM_AUTOTEST=clothes
// dresses the player in a list of outfits at several fat and muscle stats,
// rebuilds the player with CClothes::RebuildPlayer as the wardrobe does, and
// dumps the built clump (the blended geometry, skin and materials, hashed in
// vertex order) and the composited textures of the player's dictionary.
namespace autotest {

constexpr wchar_t kClothesTest[] = L"clothes";

// Runs in the first game frame. False when a game site does not match.
bool RunClothesTest();

// Optional pose diagnostic: records native blend ratios and output texture hashes.
bool StartClothesCompositionTrace();

// Sets native initial body defaults and muscle50 for cutscene comparisons.
bool PrepareCutscenePlayer();

}  // namespace autotest
