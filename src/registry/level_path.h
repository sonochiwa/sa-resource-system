#pragma once

#include "registry/content_scan.h"

#include <cstddef>
#include <string>

namespace registry {

// Resolves a logical level-file path. Long physical paths use a byte-exact
// cache copy with the original basename, preserving related IPL lookup.
bool ResolveLevelPath(const Content& content, const std::string& logical,
                      const char* level, size_t ordinal, std::string& relative);

}  // namespace registry
