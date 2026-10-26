#pragma once

#include <filesystem>

// Copies remaining native data and optional text/*.gxt unchanged. Converted
// archives/model formats and level descriptors are excluded. Returns false on
// any failed copy; reports the failing path through the converter's output.
bool CopyNativeData(const std::filesystem::path& game, const std::filesystem::path& output);

// Reject output data/text inside either matching input tree before writing.
bool NativeDataDestinationIsSeparate(const std::filesystem::path& game,
                                      const std::filesystem::path& output);
