#pragma once

#include "registry/content_scan.h"

#include <string>

namespace registry {

// Writes <game>\cache\<name> from the virtual file system's maps/<name>
// (gta.dat, default.dat): the same lines, with every logical path (one
// containing '/') replaced by its file's path relative to the game
// directory (or a short cache copy for long paths), and without the IMG line
// of models\cutscene.img when the content serves its models by name
// (NamedModelsServed and assets
// under cutscene/models). The game's own LoadLevel then reads it, one-time
// setup and all, exactly as it reads data\<name>. Returns false when a
// required file is absent or a line cannot be resolved; the caller stops
// loading instead of opening the original descriptor.
bool WriteLevelFile(const Content& content, const char* name, std::string& relativePath);

}  // namespace registry
