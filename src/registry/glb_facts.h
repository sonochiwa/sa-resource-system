#pragma once

#include "core/json.h"

#include <cstddef>
#include <string>

// Facts the registry needs from a glb before the model loads, read from the
// JSON chunk only and kept in the index cache: the asset's data, which the
// root node carries in its extras.gtasa (format.md 4), and the paintjobs.
namespace registry {

struct GlbFacts {
    // KHR_materials_variants entries: the vehicle's paintjobs (format.md 7.5).
    int variants = 0;
    // Nodes whose extras.gtasa has role root.
    int roots = 0;
    // The JSON text of the first such node's extras.gtasa.
    std::string rootData;
};

// Reads the header and the JSON chunk of a glb, not its binary chunk.
bool ReadGlbFacts(const std::wstring& path, GlbFacts& facts, std::string& error);

// Scans a JSON chunk without building the whole document: only the nodes'
// extras and the top-level extensions are parsed. False when the text is no
// JSON object.
bool ScanGlbJson(const char* json, size_t size, GlbFacts& facts, std::string& error);

std::string EncodeGlbFacts(const GlbFacts& facts);
bool DecodeGlbFacts(const std::string& text, GlbFacts& facts);

// The asset data of a glb's facts: the root node's extras.gtasa object.
// False with the reason when the glb has no root node or more than one.
bool ParseAssetData(const GlbFacts& facts, core::JsonValue& data, std::string& error);

}  // namespace registry
