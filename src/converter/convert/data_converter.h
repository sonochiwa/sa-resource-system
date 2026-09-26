#pragma once

#include <filesystem>

// The convert-data command: copies the map, path node, map collision, car
// recording and script data the game loads by path or streams from IMG
// archives into outDir, a content\base directory, with the bytes unchanged.
// Writes maps/gta.dat for the virtual file system and maps/streaming.json
// with the order the game registers the streamed files in. Returns the
// process exit code.
int RunConvertData(const std::filesystem::path& gameDir, const std::filesystem::path& outDir);
