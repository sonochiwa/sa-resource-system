#pragma once

#include "converter/convert/ped_definition.h"
#include "converter/convert/texture_library.h"

#include <string>
#include <vector>

namespace convert {

// asset.json of a ped with a peds.ide line: the line's columns as named
// fields (format.md 14.1), and the settings of the loose textures. Fails on a
// value the schema has no name for.
bool BuildPedManifest(const PedDefinition& definition,
                      const std::vector<const TextureImage*>& looseTextures, std::string& manifest,
                      std::string& error);

// asset.json of a special character DFF without an IDE line, loaded by name
// into a special slot, which supplies the ped data.
std::string BuildLoadedByNameManifest(const std::vector<const TextureImage*>& looseTextures);

}
