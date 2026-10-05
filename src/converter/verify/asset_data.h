#pragma once

#include "converter/json_reader.h"

#include <filesystem>
#include <string>

// The asset data of a converted glb (format.md 4): the extras.gtasa of its
// root node, which the registry reads.
namespace verify {

bool ReadAssetData(const std::filesystem::path& glbPath, JsonValue& data, std::string& error);

// The type the registry gives the glb of an asset path (format.md 3): its
// category folder's, and in objects the one its data names; empty when the
// glb has no asset data.
std::string RegistryType(const std::string& assetPath, const std::filesystem::path& glbPath);

// Whether the data holds the members of `expected` (the converter's JSON
// object) with equal values and no other member, besides the node keys the
// scene writes on the root (role, collisionBounds, floatKeys). On a
// difference, `difference` names the first.
bool SameAssetData(const JsonValue& data, const std::string& expected, std::string& difference);

}
