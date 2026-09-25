#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

// Read-only access to a GTA San Andreas IMG version 2 ("VER2") archive.
struct ImgEntry {
    std::string name;
    uint32_t offsetSectors = 0;
    uint32_t sizeSectors = 0;
};

class ImgArchive {
public:
    ImgArchive() = default;
    ~ImgArchive();
    ImgArchive(const ImgArchive&) = delete;
    ImgArchive& operator=(const ImgArchive&) = delete;

    bool Open(const std::filesystem::path& path, std::string& error);
    const std::vector<ImgEntry>& Entries() const { return entries; }
    bool ReadEntry(const ImgEntry& entry, std::vector<uint8_t>& bytes, std::string& error);

private:
    bool ReadDirectory(uint32_t count, std::string& error);

    FILE* file = nullptr;
    uint64_t fileSize = 0;
    std::vector<ImgEntry> entries;
};
