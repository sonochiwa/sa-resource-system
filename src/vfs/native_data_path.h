#pragma once

#include <string>
#include <string_view>

namespace vfs {

// Native files left after conversion; never reintroduce legacy model/archive
// data or the level descriptors and carmods list replaced by asset metadata.
bool IsNativeDataFile(std::string_view path);

// Complete GXT language files retain their native format and table offsets.
bool IsNativeTextFile(std::string_view path);

// Resolves native read-only data/text against CFileMgr's logical directory.
// Files outside those game trees, and every write/update mode, are excluded.
std::string NativeFilePath(std::string_view path, std::string_view directory,
                           std::string_view gameRoot, std::string_view mode);

}  // namespace vfs
