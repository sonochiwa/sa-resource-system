#pragma once

#include "converter/gltf/gltf_document.h"

#include <filesystem>
#include <string>

namespace gltf {

// Serialises the document with cgltf and writes it as a GLB container: the
// JSON chunk followed by the document's binary buffer.
bool WriteGlb(const Document& document, const std::filesystem::path& path, std::string& error);

}
