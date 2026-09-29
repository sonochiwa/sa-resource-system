#pragma once

#include "anim/library.h"

#include <cstdint>
#include <string>
#include <vector>

// Writes a library as the ANP3 package CAnimManager::LoadAnimFile reads, so
// the game itself builds the hierarchies and sequences from it.
namespace anim {

// The clips that ask for the compressed frame types but hold a time beyond
// 546 s, a translation beyond 32 m, a rotation component beyond 8 or a value
// that is not finite, which 16 bits cannot carry; WriteAnp3 keeps them in
// float frames.
std::vector<std::string> ClipsBeyondCompressedRange(const Library& library);

// A clip is stored in the compressed frame types (rotation in 1/4096, time
// in 1/60 s, translation in 1/1024, each rounded to the nearest step) unless
// it asks for floats or is beyond their range. False when a sequence name
// does not fit the 24-byte field of the format.
bool WriteAnp3(const Library& library, std::vector<uint8_t>& out, std::string& error);

}  // namespace anim
