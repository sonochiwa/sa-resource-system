#pragma once

#include "converter/img_archive.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace convert {

// Read-only access to the game directory: files inside one IMG archive
// (models\gta3.img unless Open names another) by name, and loose files by
// path relative to the game directory.
class GameFiles {
public:
    bool Open(const std::filesystem::path& gameDir, std::string& error,
              const std::string& archivePath = "models/gta3.img");

    // name is the IMG entry name, compared case-insensitively.
    bool HasImgEntry(const std::string& name) const;
    // Lower-case names of the entries the game streams, sorted.
    std::vector<std::string> ImgEntryNames() const;
    bool ReadImgEntry(const std::string& name, std::vector<uint8_t>& bytes, std::string& error);
    bool ReadLooseFile(const std::string& relative, std::vector<uint8_t>& bytes,
                       std::string& error) const;
    bool ReadLooseLines(const std::string& relative, std::vector<std::string>& lines,
                        std::string& error) const;

    const std::filesystem::path& Directory() const { return root; }

    // Paintjob TXDs of a model: IMG entries named <model><digits>.txd, in
    // directory order, which is the order the game assigns them
    // (CVehicleModelInfo::AssignRemapTxd).
    std::vector<std::string> PaintjobTxds(const std::string& model) const;

private:
    std::filesystem::path root;
    std::string archiveName;
    ImgArchive archive;
    std::map<std::string, size_t> entries;
};

}
