#pragma once

// CFileLoader::LoadLevel is where the content scan and the game meet: its
// first call (data\default.dat, at game state 8) waits for the scan and
// activates the content, and data\gta.dat is replaced by the level file of
// the virtual file system. LoadObjectTypes skips an IDE file that is gone
// and reports how many of its lines the registry replaced.
namespace registry {

// Creates both hooks or neither; live after core::ApplyQueuedHooks().
bool CreateLevelHooks();

}  // namespace registry
