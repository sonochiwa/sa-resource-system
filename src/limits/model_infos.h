#pragma once

#include <cstdint>

// Model infos of new model IDs live in plugin memory instead of the game's
// fixed stores (the vehicle store is full in vanilla, the ped store nearly
// so). A claimed ID is created by the next CModelInfo::Add*Model call for
// it from an IDE line loader: the game's constructor and Init run on plugin
// memory and the pointer goes into CModelInfo::ms_modelInfoPtrs, as the store
// version would do. The stores, and Open Limit Adjuster's replacements of
// them, are left alone.
namespace limits {

// Redirects the eight CModelInfo::Add*Model calls of the IDE line loaders;
// all or none. Takes effect at once, before the game loads its level.
bool CreateModelInfoHooks();

// Marks the ID whose next Add*Model call gets a plugin-owned model info.
// False when the hooks are not installed.
bool ClaimModelInfo(int32_t modelId);

}  // namespace limits
