#pragma once

#include <string>

// Facts the registry needs from a glb before the model loads, read from the
// JSON chunk only and kept in the index cache.
namespace registry {

struct GlbFacts {
    // KHR_materials_variants entries: the vehicle's paintjobs (format.md 5.5).
    int variants = 0;
};

bool ReadGlbFacts(const std::wstring& path, GlbFacts& facts, std::string& error);

std::string EncodeGlbFacts(const GlbFacts& facts);
bool DecodeGlbFacts(const std::string& text, GlbFacts& facts);

}  // namespace registry
