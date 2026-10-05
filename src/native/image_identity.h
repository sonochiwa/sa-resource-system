#pragma once

#include <cstddef>
#include <cstdint>

// The identity of a build of the plugin for the native store: a digest of
// the PE file's section contents, which hold all its code and data. The
// headers and the debug directory and data are left out: the linker stamps
// them with the link time and a PDB signature, which change with every link
// of the same code, while the sections change exactly when the code or data
// the native files come from can change.
namespace native {

// The digest of a PE file in memory; 0 when the bytes are no PE file.
uint64_t ImageIdentity(const uint8_t* file, size_t size);

}  // namespace native
