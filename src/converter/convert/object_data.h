#pragma once

#include "converter/convert/object_catalog.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/upgrade_catalog.h"

#include <cstdint>
#include <string>
#include <vector>

namespace convert {

// The logical path of a converted model: weapons/<name> for weap lines,
// vehicles/upgrades/<name> for the upgrade parts of veh_mods.ide,
// objects/<ide stem>/<name> for the others (directory names lower case, the
// model name as the IDE writes it).
std::string ObjectAssetPath(const ModelDefinition& definition);

// The IDE flags as names of the data: every named bit of the model type
// (objectFlag or baseFlag of gtasa-extras.schema.json). The other bits are
// returned in unnamed, which the data keeps as legacyFlags.
std::vector<std::string> ObjectFlagNames(const ModelDefinition& definition, uint32_t flags,
                                         uint32_t& unnamed);

// True for the vehicle upgrade parts of veh_mods.ide (the models carmods.dat
// names), which are upgrade assets rather than objects.
bool IsUpgradePart(const ModelDefinition& definition);

// The asset type of a converted model (format.md 3).
const char* ObjectAssetType(const ModelDefinition& definition);

// The asset data of an objs, tobj, anim, hier or weap model, the members of
// its root node's extras.gtasa. timePair and lodModel are asset paths or
// empty; flags are the IDE flags; unusedTextures are the TXD textures no
// material samples (weapon HUD textures); upgrade is the data of an upgrade
// part, else nullptr.
std::string BuildObjectData(const ModelDefinition& definition, uint32_t flags,
                            const std::string& timePair, const std::string& lodModel,
                            const std::vector<const TextureImage*>& unusedTextures,
                            const UpgradeInfo* upgrade, std::vector<std::string>& notes);

}
