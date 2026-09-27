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

std::vector<std::string> GameFiles::ImgEntryNames() const {
    std::vector<std::string> names;
    for (const auto& entry : entries) {
        names.push_back(entry.first);
    }
    return names;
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

std::vector<std::string> GameFiles::PaintjobTxds(const std::string& model) const {
    const std::string wanted = ToLowerAscii(model);
    std::vector<std::string> names;
    for (const ImgEntry& entry : archive.Entries()) {
        const std::string name = ToLowerAscii(entry.name);
        const size_t dot = name.rfind(".txd");
        if (dot == std::string::npos || dot + 4 != name.size()) {
            continue;
        }
        size_t stem = dot;
        while (stem > 0 && name[stem - 1] >= '0' && name[stem - 1] <= '9') {
            --stem;
        }
        if (stem < dot && name.compare(0, stem, wanted) == 0 && stem == wanted.size() &&
            entries.at(name) == static_cast<size_t>(&entry - archive.Entries().data())) {
            names.push_back(name.substr(0, dot));
        }
    }
    return names;
}

bool GameFiles::ReadLooseLines(const std::string& relative, std::vector<std::string>& lines,
                               std::string& error) const {
    return ReadFileLines(root / std::filesystem::u8path(relative), lines, error);
}

}
