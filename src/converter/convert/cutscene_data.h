#pragma once

#include "converter/convert/game_files.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

// Directory of cutscene data below content/base: cutscene/<name>/.
constexpr const char* kCutsceneDataDir = "cutscene";
constexpr const char* kCutsceneDataArchive = "anim/cuts.img";

// One cutscene of anim\cuts.img: its lower-case name and which of the
// definition (.cut), camera path (.dat) and animation (.ifp) files it has.
struct CutsceneSource {
    std::string name;
    bool cut = false;
    bool dat = false;
    bool ifp = false;
};

// The cutscenes of anim\cuts.img by name, in directory order of their first
// file.
bool ListCutscenes(const std::filesystem::path& gameDir, std::vector<CutsceneSource>& cutscenes,
                   std::string& error);

// Copies a cutscene's .cut and .dat files from the opened anim\cuts.img
// unchanged, without the zero bytes that pad them to whole sectors, to
// <outDir>/content/base/cutscene/<name>/ (format.md 2.2: data files keep
// their names and format). The .ifp is the animation library anims/<name>,
// which the animation conversion writes.
bool ConvertCutsceneData(GameFiles& archive, const CutsceneSource& cutscene,
                         const std::filesystem::path& outDir, std::vector<std::string>& written,
                         std::string& error);

// The file of a cutscene inside the output: cutscene/<name>/<name>.<extension>.
std::filesystem::path CutsceneDataFile(const std::filesystem::path& outDir,
                                       const std::string& name, const std::string& extension);

}
