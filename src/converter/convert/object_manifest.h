#pragma once

#include "converter/convert/object_catalog.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/upgrade_catalog.h"

#include <cstdint>
#include <string>
#include <vector>

namespace convert {

// The last path segment for a model name: characters logical paths do not
// allow (format.md 2.4) become '_'. The manifest then names the model with
// modelName.
std::string AssetSegment(const std::string& modelName);

// The logical path of a converted model: weapons/<segment> for weap lines,
// vehicles/upgrades/<segment> for the upgrade parts of veh_mods.ide,
// objects/<ide stem>/<segment> for the others (directory names lower case,
// the segment as the IDE writes the model name).
std::string ObjectAssetPath(const ModelDefinition& definition);

// The IDE flags as manifest names: every named bit of the model type
// (objectFlag or baseFlag of asset.schema.json). The other bits are returned
// in unnamed, which the manifest keeps as legacyFlags.
std::vector<std::string> ObjectFlagNames(const ModelDefinition& definition, uint32_t flags,
                                         uint32_t& unnamed);

// True for the vehicle upgrade parts of veh_mods.ide (the models carmods.dat
// names), which are upgrade assets rather than objects.
bool IsUpgradePart(const ModelDefinition& definition);

// The asset.json type of a converted model.
const char* ObjectManifestType(const ModelDefinition& definition);

// asset.json of an objs, tobj, anim, hier or weap model. timePair and lod
// are asset paths or empty; flags are the IDE flags; looseTextures are the PNG files beside the glb (weapon HUD textures);
// upgrade is the data of an upgrade part, else nullptr.
std::string BuildObjectManifest(const ModelDefinition& definition, uint32_t flags,
                                const std::string& timePair, const std::string& lod,
                                const std::vector<const TextureImage*>& looseTextures,
                                const UpgradeInfo* upgrade, std::vector<std::string>& notes);

}
