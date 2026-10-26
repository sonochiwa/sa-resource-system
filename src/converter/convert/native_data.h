#pragma once

#include <filesystem>

// Copies remaining native data files without rewriting their bytes. Converted
// archives/model formats and level descriptors are excluded. Returns false on
// any failed copy; reports the failing path through the converter's output.
bool CopyNativeData(const std::filesystem::path& game, const std::filesystem::path& output);

// Reject output data inside the input tree before writing any output file.
bool NativeDataDestinationIsSeparate(const std::filesystem::path& game,
                                      const std::filesystem::path& output);
