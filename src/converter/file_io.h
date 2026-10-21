#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Opens the file read-only; the game directory is never opened for writing.
bool ReadFileBytes(const std::filesystem::path& path, std::vector<uint8_t>& bytes,
                   std::string& error);

// Splits the file at LF; a CR before the LF stays in the line.
bool ReadFileLines(const std::filesystem::path& path, std::vector<std::string>& lines,
                   std::string& error);

// Replaces one complete file through a unique sibling. A failed write or
// replacement keeps the destination intact; hard termination can leave a sibling.
bool WriteFileBytes(const std::filesystem::path& path, const void* data, size_t size,
                    std::string& error);

bool WriteFileText(const std::filesystem::path& path, std::string_view text, std::string& error);

#if defined(RESOURCESYSTEM_TESTS)
// Unit-test process only: pause after a written chunk, before publication.
void SetFileWriteCheckpointForTest(void (*checkpoint)());
#endif

// Creates the directory and its missing parents.
bool MakeDirectories(const std::filesystem::path& directory, std::string& error);

std::string PathToUtf8(const std::filesystem::path& path);
