#pragma once

#include "converter/formats/ifp.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace verify {

// How the rebuilt sequences compare with the IFP's, sequence by sequence.
struct RebuildTally {
    size_t sequences = 0;
    // Every field the engine reads and every key bit is the same.
    size_t identical = 0;
    // Differs only where the engine reads nothing: the name of a sequence
    // bound by bone tag, the case of a name, the scale of an ANPK KRTS key.
    size_t unread = 0;
    // Left out because a later sequence binds the same frame; the clip keeps
    // its length.
    size_t superseded = 0;
    size_t differing = 0;

    void Add(const RebuildTally& other);
};

// Rebuilds the package the plugin hands the game from the glb (ANPK for a
// cutscene, else ANP3), with the x87 unit at the 24-bit precision the game
// runs it with, and compares it with the IFP: clips, flags, sequence
// bindings, frame types and every key bit. Prints one summary line and the
// first differences of each kind. Returns false when the rebuild fails or a
// sequence differs in something the engine reads.
bool CheckRebuild(const std::string& label, const std::string& blockName, bool cutscene,
                  const std::vector<uint8_t>& glb, const formats::IfpFile& ifp,
                  RebuildTally& tally);

}
