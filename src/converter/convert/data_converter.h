#pragma once

#include <filesystem>

// The convert-data command: copies the map, object type, path node, map
// collision, car recording, script, FX project and remaining native data loaded by path or
// streams from IMG archives into outDir, a content directory, with the
// bytes unchanged. Writes maps/default.dat and maps/gta.dat for the virtual
// file system and maps/streaming.json with the order the game registers the
// streamed files, texture dictionaries and animation blocks in. Returns the
// process exit code.
int RunConvertData(const std::filesystem::path& gameDir, const std::filesystem::path& outDir);
