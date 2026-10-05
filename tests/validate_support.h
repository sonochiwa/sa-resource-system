#pragma once

#include "converter/validate/report.h"

#include <cstddef>
#include <string>
#include <vector>

// The mods the validate tests write, and validate run over them.
namespace tests {

// The glTF members after the nodes of the test glbs: one triangle (positions,
// u16 indices, u8 colours) in the meshes tri (0), tri_u8 (1), col (2) and
// col_bad (3), the materials body and collision, and the scene.
extern const char kGlbTail[];

// The extras.gtasa of a root without asset data.
extern const char kRoot[];

// The data of a world object.
extern const char kObjectData[];

// The BIN chunk the buffer of kGlbTail describes.
std::string TriangleBinary();

// A glb whose node 0 is the root (with the given extras) and parent of the
// other nodes; extra adds top-level members.
std::string Glb(const std::string& rootExtras, const std::vector<std::string>& nodes,
                const std::string& extra = std::string());

// The glb with the members of `data` added to its root node's extras.gtasa
// (format.md 4); a glb without a root stays as it is.
std::string WithData(const std::string& glb, const std::string& data);

// Writes <mod>\<path>.glb: the glb with the asset data on its root.
void WriteAsset(const std::wstring& mod, const std::string& path, const std::string& data,
                const std::string& glb);

struct ValidationResult {
    validate::Report report;
    size_t assets = 0;
    std::string error;

    // Whether a diagnostic of that severity names the text in its message or
    // subject.
    bool Has(validate::Severity severity, const std::string& text) const;
    // Every diagnostic, for the failure message.
    std::string Dump() const;
};

// Runs validate on a mods directory, mod, zip, asset or glb.
void RunValidate(const std::wstring& path, ValidationResult& result);

}  // namespace tests
