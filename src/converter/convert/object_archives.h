#pragma once

#include "converter/img_archive.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace convert {

// models\gta3.img and models\gta_int.img, searched as the streaming
// directory binds them: an entry name loads from the first archive that
// holds it, and within an archive from its first entry of that name.
class ArchiveSet {
public:
    struct Located {
        size_t archive = 0;
        size_t entry = 0;
    };

    bool Open(const std::filesystem::path& gameDir, std::string& error);

    bool Has(const std::string& name) const;
    // The archive ("gta3.img" or "gta_int.img") an entry name loads from.
    std::string ArchiveOf(const std::string& name) const;
    bool Read(const std::string& name, std::vector<uint8_t>& bytes, std::string& error);
    // Every entry with this extension, archives in load order, entries in
    // directory order, duplicates of an earlier name skipped.
    std::vector<std::string> EntriesWithExtension(const std::string& extension) const;

private:
    std::vector<std::string> names;
    std::vector<std::unique_ptr<ImgArchive>> archives;
    std::map<std::string, Located> located;
    std::vector<std::pair<std::string, Located>> ordered;
};

}
