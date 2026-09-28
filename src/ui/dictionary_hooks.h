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

// Binds each streamed dictionary slot (a radar tile) whose folder has a
// current cooked TXD to it, so the slot streams the cooked file, and makes
// the others cook theirs when they first build. Runs after the IMG
// directories are read; returns the number of slots bound.
size_t BindStreamedDictionaries();

// The cooked dictionary of a streamed folder's slot, built off the main
// thread once BindStreamedDictionaries ran; empty for other slots.
std::vector<uint8_t> CookStreamedDictionary(int32_t txdIndex);

// For the streaming TXD loader: the TXD file of a streamed dictionary's
// folder (a radar tile), or empty for any other slot.
std::vector<uint8_t> BuildStreamedDictionary(int32_t txdIndex);

}  // namespace ui
