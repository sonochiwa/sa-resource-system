#include "converter/convert/cutscene_data.h"

#include "converter/ascii_text.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"

#include <map>

namespace convert {

namespace {

// Strips the sector padding: the files are text, which never holds a NUL.
void TrimPadding(std::vector<uint8_t>& bytes) {
    while (!bytes.empty() && bytes.back() == 0) {
        bytes.pop_back();
    }
}

}

bool ListCutscenes(const std::filesystem::path& gameDir, std::vector<CutsceneSource>& cutscenes,
                   std::string& error) {
    ImgArchive archive;
    if (!archive.Open(gameDir / std::filesystem::u8path(kCutsceneDataArchive), error)) {
        return false;
    }
    std::map<std::string, size_t> byName;
    for (const ImgEntry& entry : archive.Entries()) {
        std::string name;
        std::string extension;
        SplitFileName(entry.name, name, extension);
        if (extension != "cut" && extension != "dat" && extension != "ifp") {
            continue;
        }
        auto found = byName.find(name);
        if (found == byName.end()) {
            found = byName.emplace(name, cutscenes.size()).first;
            cutscenes.push_back(CutsceneSource{name});
        }
        CutsceneSource& cutscene = cutscenes[found->second];
        cutscene.cut = cutscene.cut || extension == "cut";
        cutscene.dat = cutscene.dat || extension == "dat";
        cutscene.ifp = cutscene.ifp || extension == "ifp";
    }
    return true;
}

std::filesystem::path CutsceneDataFile(const std::filesystem::path& outDir,
                                       const std::string& name, const std::string& extension) {
    return outDir / std::filesystem::u8path(kBaseContentDir) /
           std::filesystem::u8path(kCutsceneDataDir) / std::filesystem::u8path(name) /
           std::filesystem::u8path(name + "." + extension);
}

bool ConvertCutsceneData(GameFiles& archive, const CutsceneSource& cutscene,
                         const std::filesystem::path& outDir, std::vector<std::string>& written,
                         std::string& error) {
    for (const char* extension : {"cut", "dat"}) {
        const bool present = std::string(extension) == "cut" ? cutscene.cut : cutscene.dat;
        if (!present) {
            continue;
        }
        std::vector<uint8_t> bytes;
        if (!archive.ReadImgEntry(cutscene.name + "." + extension, bytes, error)) {
            return false;
        }
        TrimPadding(bytes);
        const std::filesystem::path path = CutsceneDataFile(outDir, cutscene.name, extension);
        if (!MakeDirectories(path.parent_path(), error) ||
            !WriteFileBytes(path, bytes.data(), bytes.size(), error)) {
            return false;
        }
        written.push_back(PathToUtf8(path));
    }
    return true;
}

}
