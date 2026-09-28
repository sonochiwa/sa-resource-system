#include "converter/convert/object_archives.h"

#include "converter/ascii_text.h"

namespace convert {

namespace {

constexpr const char* kArchives[] = {"models/gta3.img", "models/gta_int.img"};

}

bool ArchiveSet::Open(const std::filesystem::path& gameDir, std::string& error) {
    for (const char* relative : kArchives) {
        auto archive = std::make_unique<ImgArchive>();
        if (!archive->Open(gameDir / std::filesystem::u8path(relative), error)) {
            return false;
        }
        const size_t index = archives.size();
        const std::vector<ImgEntry>& entries = archive->Entries();
        for (size_t i = 0; i < entries.size(); ++i) {
            const std::string name = ToLowerAscii(entries[i].name);
            if (located.emplace(name, Located{index, i}).second) {
                ordered.emplace_back(name, Located{index, i});
            }
        }
        const std::string path = relative;
        names.push_back(path.substr(path.find('/') + 1));
        archives.push_back(std::move(archive));
    }
    return true;
}

bool ArchiveSet::Has(const std::string& name) const {
    return located.count(ToLowerAscii(name)) != 0;
}

std::string ArchiveSet::ArchiveOf(const std::string& name) const {
    const auto found = located.find(ToLowerAscii(name));
    return found != located.end() ? names[found->second.archive] : std::string();
}

bool ArchiveSet::Read(const std::string& name, std::vector<uint8_t>& bytes, std::string& error) {
    const auto found = located.find(ToLowerAscii(name));
    if (found == located.end()) {
        error = "no archive entry " + name;
        return false;
    }
    ImgArchive& archive = *archives[found->second.archive];
    return archive.ReadEntry(archive.Entries()[found->second.entry], bytes, error);
}

std::vector<std::string> ArchiveSet::EntriesWithExtension(const std::string& extension) const {
    std::vector<std::string> result;
    const std::string suffix = "." + ToLowerAscii(extension);
    for (const auto& [name, where] : ordered) {
        if (name.size() > suffix.size() &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
            result.push_back(name);
        }
    }
    return result;
}

}
