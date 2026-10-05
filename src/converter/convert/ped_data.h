#pragma once

#include "converter/convert/ped_definition.h"
#include "converter/convert/texture_library.h"

#include <string>
#include <vector>

namespace convert {

// The asset data of a ped with a peds.ide line: the line's columns as named
// fields (format.md 4.2), and the settings of the unused textures. Fails on
// a value the schema has no name for.
bool BuildPedData(const PedDefinition& definition,
                  const std::vector<const TextureImage*>& unusedTextures, std::string& data,
                  std::string& error);

// The asset data of a special character DFF without an IDE line, loaded by
// name into a special slot, which supplies the ped data.
std::string BuildLoadedByNameData(const std::vector<const TextureImage*>& unusedTextures);

}
