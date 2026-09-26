#pragma once

#include "converter/convert/object_catalog.h"

#include <cstdint>
#include <string>
#include <vector>

namespace convert {

// The logical path of a converted model: weapons/<model> for weap lines,
// objects/<ide stem>/<model> for the others (directory names lower case,
// the model name as the IDE writes it).
std::string ObjectAssetPath(const ModelDefinition& definition);

// The IDE flags as manifest names: every bit the engine reads for the model
// type (objectFlag or baseFlag of asset.schema.json). Bits without a reader
// or without a name are listed in dropped.
std::vector<std::string> ObjectFlagNames(const ModelDefinition& definition, uint32_t flags,
                                         uint32_t& dropped);

// asset.json of an objs, tobj, anim, hier or weap model. timePair and lod
// are asset paths or empty; flags are the flags the glb agrees with.
std::string BuildObjectManifest(const ModelDefinition& definition, uint32_t flags,
                                const std::string& timePair, const std::string& lod,
                                std::vector<std::string>& notes);

}
