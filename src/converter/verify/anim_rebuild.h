#pragma once

#include "converter/formats/ifp.h"

#include <cstdint>
#include <string>
#include <vector>

namespace verify {

// Rebuilds the package the plugin hands the game from the glb (ANPK for a
// cutscene, else ANP3) and compares what the game makes of it with what it
// makes of the IFP: clips, sequence bindings and frame types, and every key
// value bit for bit. Prints one summary line and the first differences of
// each kind. Returns false when the rebuild fails or a difference is left
// that the conversion does not explain.
bool CheckRebuild(const std::string& label, const std::string& blockName, bool cutscene,
                  const std::vector<uint8_t>& glb, const formats::IfpFile& ifp);

}
