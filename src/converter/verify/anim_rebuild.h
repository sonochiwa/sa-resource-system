#pragma once

#include "converter/formats/ifp.h"

#include <cstdint>
#include <string>
#include <vector>

namespace verify {

// Rebuilds the ANP3 package the plugin hands the game from the glb and
// compares it with the IFP field by field: clips, sequence bindings and
// frame types, and every stored key value bit for bit. Prints one summary
// line and the first differences of each kind. Returns false when the
// rebuild fails or an ANP3 IFP is not reproduced exactly.
bool CheckRebuild(const std::string& label, const std::string& blockName,
                  const std::vector<uint8_t>& glb, const formats::IfpFile& ifp);

}
