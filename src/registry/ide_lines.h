#pragma once

#include "core/json.h"
#include "registry/asset.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

// Turns a manifest back into the IDE line the game's own per-line loader
// (CFileLoader::LoadObject, LoadVehicleObject, ...) parses, so a model info
// built from asset.json gets exactly the engine semantics of an IDE model.
namespace registry {

// Resolves an asset path to its model ID, -1 when unknown.
using IdLookup = std::function<int32_t(std::string_view path)>;

// Builds the columns after the texture dictionary column, space separated
// as the game's LoadLine leaves them. Fails with a reason for a manifest the
// line cannot express.
bool BuildIdeTail(const core::JsonValue& manifest, AssetType type, const IdLookup& lookup,
                  std::string& tail, std::string& error);

// The complete line: "<id> <model> <txd> <tail>".
std::string ComposeIdeLine(int32_t id, const std::string& modelName, const std::string& txd,
                           const std::string& tail);

}  // namespace registry
