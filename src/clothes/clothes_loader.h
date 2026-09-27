#pragma once

#include "game/rw_types.h"

#include <cstdint>
#include <vector>

// Serves clothes from the content instead of models\player.img. The clothes
// builder looks every item and texture up in its player.img directory and
// requests the file position it finds; the hooks answer the lookup for
// content items with a file of the virtual image and send the request there.
// The streamed clump and dictionary are then built from the glb and the PNG.
// An item that fails its checks is looked up in player.img as before.
namespace clothes {

// Queues the hooks on CDirectory::FindItem and CStreaming::RequestFile. False
// when a site does not match; the builder then reads player.img.
bool CreateClothesHooks();

using LoadClumpFileFunction = bool(__cdecl*)(game::RwStream*, uint32_t);

// CFileLoader::LoadClumpFile of a clothes slot (384-393) whose request the
// hooks sent to content: builds the clump and sets it, or on failure loads the
// item's player.img DFF through original. False when the request was not
// served from content.
bool LoadClump(game::RwStream* stream, int32_t modelId, LoadClumpFileFunction original);

// The TXD file, built from the PNG, of a texture dictionary slot whose request
// the hooks sent to content. Empty when the request was not served from
// content (a PNG that does not decode is looked up in player.img instead).
std::vector<uint8_t> BuildTxd(int32_t txdIndex);

}  // namespace clothes
