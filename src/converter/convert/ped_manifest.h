#pragma once

#include "converter/convert/ped_definition.h"

#include <string>

namespace convert {

// asset.json of a ped with a peds.ide line: the line's columns as named
// fields (format.md 14.1). Fails on a value the schema has no name for.
bool BuildPedManifest(const PedDefinition& definition, std::string& manifest, std::string& error);

// asset.json of a special character DFF without an IDE line, loaded by name
// into a special slot, which supplies the ped data.
std::string BuildLoadedByNameManifest();

}
