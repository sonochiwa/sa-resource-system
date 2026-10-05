#pragma once

// The rules the loader builds texture rasters and dictionaries by
// (format.md 5.7, 13): the sRGB curve, mip levels in linear light and
// renormalised normal maps, the encoder version the texture cache is keyed
// by, the order of DDS, whole-block check and cache, the 31-character texture
// names and the later texture of a name replacing the earlier, and what
// validate reports about them, specular data and 16-bit PNGs.
namespace tests {

void RunTextureRuleTests();

}  // namespace tests
