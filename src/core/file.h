#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace core {

// Reads a whole file. Fails for files over 256 MB, which no asset reaches.
bool ReadWholeFile(const std::wstring& path, std::vector<uint8_t>& contents);

bool FileExists(const std::wstring& path);

// Writes the file through a temporary sibling that replaces it, so a reader
// never sees a partial file. Creates missing directories.
bool WriteWholeFile(const std::wstring& path, const std::vector<uint8_t>& contents);

// Names (not paths) of the subdirectories or of the files matching a pattern
// such as L"*.png" in a directory.
std::vector<std::wstring> ListSubdirectories(const std::wstring& directory);
std::vector<std::wstring> ListFiles(const std::wstring& directory, const wchar_t* pattern);

}  // namespace core
