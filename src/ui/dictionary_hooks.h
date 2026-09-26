#pragma once

#include <cstdint>
#include <vector>

// Builds the model-less texture dictionaries from their PNG folders when the
// game loads them: by path through CTxdStore::LoadTxd(int32, const char*)
// (fonts, HUD, menus, loading screens, particles, effects, grass, script
// sprites) or CFileLoader::LoadTexDictionary (TEXDICTION lines), and by
// slot through the streaming TXD loader (radar tiles). A dictionary without
// a folder, or whose folder does not build, loads from its TXD file.
namespace ui {

// Queues both path hooks; they are live after core::ApplyQueuedHooks().
bool CreateDictionaryHooks();

// For the streaming TXD loader: the TXD file of a streamed dictionary's
// folder (a radar tile), or empty for any other slot.
std::vector<uint8_t> BuildStreamedDictionary(int32_t txdIndex);

}  // namespace ui
