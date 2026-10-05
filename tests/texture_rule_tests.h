#pragma once

// The rules the loader builds texture rasters by (format.md 5.7, 13.2): the
// sRGB curve, mip levels in linear light and renormalised normal maps, the
// encoder version the texture cache is keyed by, and the order of DDS,
// whole-block check and cache.
namespace tests {

void RunTextureRuleTests();

}  // namespace tests
