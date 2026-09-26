#pragma once

#include "anim/library.h"

#include <cstdint>
#include <string>
#include <vector>

// Writes a library as the ANP3 package CAnimManager::LoadAnimFile reads, so
// the game itself builds the hierarchies and sequences from it.
namespace anim {

// A clip is stored in the compressed frame types (rotation in 1/4096, time
// in 1/60 s, translation in 1/1024) unless it asks for floats or a value is
// out of their range. False when a sequence name does not fit the 24-byte
// field of the format.
bool WriteAnp3(const Library& library, std::vector<uint8_t>& out, std::string& error);

}  // namespace anim
