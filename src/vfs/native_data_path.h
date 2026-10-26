#pragma once

#include <string>
#include <string_view>

namespace vfs {

// Native files left after conversion; never reintroduce legacy model/archive
// data or the level descriptors and carmods list replaced by asset metadata.
bool IsNativeDataFile(std::string_view path);

// Resolves native read-only data paths against CFileMgr's logical directory.
// Files outside the game's data tree, and every write/update mode, are excluded.
std::string NativeDataPath(std::string_view path, std::string_view directory,
                           std::string_view gameRoot, std::string_view mode);

}  // namespace vfs
