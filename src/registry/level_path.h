#pragma once

#include "registry/content_scan.h"

#include <cstddef>
#include <string>

namespace registry {

size_t LevelPathStart(const std::string& line);
bool LevelPathBounded(const std::string& line);
bool LevelPathFits(const std::string& path);
std::string LevelPathAlias(const std::string& logical, const char* level, size_t ordinal);

// Resolves a logical level-file path. Long physical paths use a byte-exact
// cache copy with the original basename, preserving related IPL lookup.
// Pointer-based level keywords pass bounded=false and need no short alias.
bool ResolveLevelPath(const Content& content, const std::string& logical,
                      const char* level, size_t ordinal, std::string& relative,
                      bool bounded = true);

}  // namespace registry
