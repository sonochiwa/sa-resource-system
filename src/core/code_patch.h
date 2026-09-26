#pragma once

#include "core/patch.h"

#include <cstddef>

namespace core {

// Verifies the site's expected bytes, then overwrites `size` bytes at
// site.address + offset. Logs and leaves the code alone when the bytes
// differ (another plugin patched it) or the page cannot be made writable.
bool PatchCode(const CodeSite& site, size_t offset, const void* bytes, size_t size);

}  // namespace core
