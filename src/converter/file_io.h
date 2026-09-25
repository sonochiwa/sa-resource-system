#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Opens the file read-only; the game directory is never opened for writing.
bool ReadFileBytes(const std::filesystem::path& path, std::vector<uint8_t>& bytes,
                   std::string& error);

bool WriteFileText(const std::filesystem::path& path, std::string_view text, std::string& error);

std::string PathToUtf8(const std::filesystem::path& path);
