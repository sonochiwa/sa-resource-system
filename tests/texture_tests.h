#pragma once

#include <cstdint>
#include <string>

// The DDS a PNG carries (format.md 13.1): the recorded PNG hash, when the
// loader takes the DDS, how glbs link it and how the texture folder scan
// finds it; and the test images the validate tests use.
namespace tests {

void RunTextureTests();

// A PNG header of an RGB image of that size: enough for every reader that
// looks at the header only.
std::string TestPng(uint32_t width, uint32_t height);

// A DXT1 DDS of that size, with every mip level when mipmaps is set,
// recording source as the SHA-256 of its PNG (none when empty).
std::string TestDds(uint32_t width, uint32_t height, bool mipmaps, const std::string& source);

}  // namespace tests
