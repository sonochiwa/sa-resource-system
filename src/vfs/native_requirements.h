#pragma once

#include <string>
#include <vector>

namespace vfs {
class FileIndex;

// Required entry files of the supported 1.0 US installation. Both startup and
// whole-game validate use this check; a partial mod is not a complete game.
const std::vector<std::string>& RequiredNativeFiles();
std::vector<std::string> MissingNativeFiles(const FileIndex& files);

}  // namespace vfs
