#pragma once

#include "registry/asset.h"

#include <cstdint>
#include <vector>

// Which served model a texture dictionary slot is bound to and built from.
namespace vfs {

// A served model that uses a dictionary slot, listed in asset order.
struct DictionaryUser {
    int32_t modelId = -1;
    registry::AssetType type = registry::AssetType::kObject;
};

// Vehicles and peds have dictionaries of their own; the other types share
// the engine's dictionaries by name.
bool OwnsDictionary(registry::AssetType type);

// The user a slot binds and builds from: the first vehicle or ped whose own
// dictionary it is, ahead of the objects that also name it (vehicle upgrade
// parts name their vehicle's dictionary), else the first user. nullptr
// without users.
const DictionaryUser* SlotOwner(const std::vector<DictionaryUser>& users);

}  // namespace vfs
