#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Builds the model-less texture dictionaries from their PNG folders when the
// game loads them: by path through CTxdStore::LoadTxd(int32, const char*)
// (fonts, HUD, menus, loading screens, particles, effects, grass, script
// sprites) or CFileLoader::LoadTexDictionary (TEXDICTION lines), and by
// slot through the streaming TXD loader (radar tiles). A dictionary without
// a folder loads from its TXD file as before; one whose folder does not build
// is logged and not loaded.
namespace ui {

// Queues both path hooks; they are live after core::ApplyQueuedHooks().
bool CreateDictionaryHooks();

// True once CreateDictionaryHooks succeeded, so folders stand for their
// dictionaries.
bool DictionaryHooksCreated();

// Binds each streamed dictionary slot (a radar tile) to its folder's
// current native TXD, or else to one of the folder's PNG files, and makes
// the slot store its TXD when it first builds without one. Runs after the
// streaming order is registered; returns the number of native files bound.
size_t BindStreamedDictionaries();

// The native dictionary of a streamed folder's slot, built off the main
// thread once BindStreamedDictionaries ran; empty for other slots.
std::vector<uint8_t> BuildNativeStreamedDictionary(int32_t txdIndex);

// For the streaming TXD loader: the TXD file of a streamed dictionary's
// folder (a radar tile), or empty for any other slot.
std::vector<uint8_t> BuildStreamedDictionary(int32_t txdIndex);

}  // namespace ui
