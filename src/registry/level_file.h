#pragma once

#include "registry/content_scan.h"

#include <string>

namespace registry {

// Writes <game>\cache\gta.dat from the virtual file system's maps/gta.dat:
// the same lines, with every logical path (one containing '/') replaced by
// its file's path relative to the game directory, and without the IMG line of
// models\cutscene.img when the content serves the cutscene models by name
// (NamedModelsServed and assets under cutscene/models). The game's own LoadLevel
// then reads it, one-time setup and all, exactly as it reads data\gta.dat.
// Returns false, with the vanilla file to be used, when maps/gta.dat is
// absent or a line cannot be resolved.
bool WriteLevelFile(const Content& content, std::string& relativePath);

}  // namespace registry
