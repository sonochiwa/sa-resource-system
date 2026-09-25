#include "converter/convert/game_files.h"

#include "converter/ascii_text.h"
#include "converter/file_io.h"

namespace convert {

namespace {

constexpr const char* kVehicleArchive = "models/gta3.img";

}

bool GameFiles::Open(const std::filesystem::path& gameDir, std::string& error) {
    root = gameDir;
    if (!archive.Open(root / std::filesystem::u8path(kVehicleArchive), error)) {
        return false;
    }
    const std::vector<ImgEntry>& list = archive.Entries();
    for (size_t i = 0; i < list.size(); ++i) {
        // The first entry of a name wins, as in the game's streaming directory.
        entries.emplace(ToLowerAscii(list[i].name), i);
    }
    return true;
}

bool GameFiles::HasImgEntry(const std::string& name) const {
    return entries.count(ToLowerAscii(name)) != 0;
}

bool GameFiles::ReadImgEntry(const std::string& name, std::vector<uint8_t>& bytes,
                             std::string& error) {
    const auto found = entries.find(ToLowerAscii(name));
    if (found == entries.end()) {
        error = std::string(kVehicleArchive) + " has no entry " + name;
        return false;
    }
    return archive.ReadEntry(archive.Entries()[found->second], bytes, error);
}

bool GameFiles::ReadLooseFile(const std::string& relative, std::vector<uint8_t>& bytes,
                              std::string& error) const {
    return ReadFileBytes(root / std::filesystem::u8path(relative), bytes, error);
}

bool GameFiles::ReadLooseLines(const std::string& relative, std::vector<std::string>& lines,
                               std::string& error) const {
    return ReadFileLines(root / std::filesystem::u8path(relative), lines, error);
}

}
