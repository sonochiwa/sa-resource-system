#pragma once

#include "anim/library.h"

#include <cstdint>
#include <string>
#include <vector>

// Writes a library as an ANPK package, the float format of the cutscene
// animations. The game's loader then applies its own rules to it: which
// clips it compresses, how it cuts floats to 16 bits, the conjugated
// rotations of the format.
namespace anim {

// False when a clip or sequence name does not fit the package.
bool WriteAnpk(const Library& library, std::vector<uint8_t>& out, std::string& error);

// The package the loader hands the game: ANPK when the caller needs one (a
// cutscene, or ANPK data the package replaces) or the library has
// floatKeys, else ANP3 (anp3_writer.h).
bool WritePackage(const Library& library, bool anpk, std::vector<uint8_t>& out,
                  std::string& error);

}  // namespace anim
