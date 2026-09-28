#include "converter/convert/ui_sources.h"

#include "converter/ascii_text.h"
#include "converter/file_io.h"

#include <algorithm>
#include <cstdio>
#include <system_error>

namespace convert {

namespace {

// Engine dictionaries with a fixed path (engine-name-magic.md 5.1) and their
// folders.
struct FixedSource {
    const char* path;
    const char* folder;
};

constexpr FixedSource kFixedSources[] = {
    {"models/fonts.txd", "ui/fonts"},
    {"models/pcbtns.txd", "ui/pcbtns"},
    {"models/hud.txd", "ui/hud"},
    {"models/fronten1.txd", "ui/frontend1"},
    {"models/fronten2.txd", "ui/frontend2"},
    {"models/fronten3.txd", "ui/frontend3"},
    {"models/fronten_pc.txd", "ui/frontend_pc"},
    {"models/particle.txd", "textures/particle"},
    {"models/effectsPC.txd", "textures/effects"},
    {"models/grass/plant1.txd", "textures/grass"},
    {"models/misc.txd", "textures/misc"},
};

// CLoadingScreen::LoadSplashes reads models/txd/loadscs.txd into the loadsc0
// slot; every other models/txd file is a LOAD_TEXTURE_DICTIONARY target of
// the scripts (slot script).
constexpr const char* kScriptDirectory = "models/txd";
constexpr const char* kSplashFile = "loadscs.txd";
constexpr const char* kSplashFolder = "ui/loadscs";
constexpr const char* kScriptFolder = "ui/script/";
// models/generic holds vehicle.txd and TEXDICTION dictionaries (commented out
// in vanilla default.dat). vehicle.txd becomes the folder of the textures
// the vehicle glbs share by uri, which the vehicle converter fills with the
// same files.
constexpr const char* kGenericDirectory = "models/generic";
constexpr const char* kSharedVehicleFile = "vehicle.txd";
constexpr const char* kSharedVehicleFolder = "textures/shared/vehicle";
constexpr const char* kTexturesFolder = "textures/";
// CRadar::LoadTextures binds radar00..radar143 by name; gta3.img holds them.
constexpr int kRadarTiles = 144;
constexpr const char* kRadarArchive = "models/gta3.img/";
constexpr const char* kRadarFolder = "ui/radar/";

std::string LastSegment(const std::string& folder) {
    return folder.substr(folder.find_last_of('/') + 1);
}

// The .txd files of a directory, sorted by lower-case name.
std::vector<std::string> ListTxdFiles(const std::filesystem::path& directory) {
    std::vector<std::string> names;
    std::error_code code;
    for (const auto& entry : std::filesystem::directory_iterator(directory, code)) {
        const std::string name = PathToUtf8(entry.path().filename());
        std::string stem;
        std::string extension;
        SplitFileName(name, stem, extension);
        if (entry.is_regular_file(code) && extension == "txd") {
            names.push_back(name);
        }
    }
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
        return ToLowerAscii(a) < ToLowerAscii(b);
    });
    return names;
}

void AddLoose(std::vector<TextureSetSource>& sources, const std::string& path,
              const std::string& folder) {
    sources.push_back({LastSegment(folder), folder, path, std::string()});
}

}

bool ListTextureSetSources(const std::filesystem::path& gameDir, const GameFiles& files,
                           std::vector<TextureSetSource>& sources, std::string& error) {
    std::error_code code;
    for (const FixedSource& fixed : kFixedSources) {
        if (std::filesystem::is_regular_file(gameDir / std::filesystem::u8path(fixed.path),
                                             code)) {
            AddLoose(sources, fixed.path, fixed.folder);
        }
    }
    const std::filesystem::path scripts = gameDir / std::filesystem::u8path(kScriptDirectory);
    for (const std::string& file : ListTxdFiles(scripts)) {
        std::string stem;
        std::string extension;
        SplitFileName(file, stem, extension);
        const bool splash = ToLowerAscii(file) == kSplashFile;
        AddLoose(sources, std::string(kScriptDirectory) + "/" + file,
                 splash ? kSplashFolder : kScriptFolder + stem);
    }
    const std::filesystem::path generic = gameDir / std::filesystem::u8path(kGenericDirectory);
    for (const std::string& file : ListTxdFiles(generic)) {
        std::string stem;
        std::string extension;
        SplitFileName(file, stem, extension);
        AddLoose(sources, std::string(kGenericDirectory) + "/" + file,
                 ToLowerAscii(file) == kSharedVehicleFile ? kSharedVehicleFolder
                                                          : kTexturesFolder + stem);
    }
    for (int tile = 0; tile < kRadarTiles; ++tile) {
        char name[16];
        std::snprintf(name, sizeof(name), "radar%02d", tile);
        const std::string entry = std::string(name) + ".txd";
        if (files.HasImgEntry(entry)) {
            sources.push_back(
                {name, kRadarFolder + std::string(name), kRadarArchive + entry, entry});
        }
    }
    if (sources.empty()) {
        error = "the game directory has none of the model-less texture dictionaries";
        return false;
    }
    return true;
}

bool ReadTextureSetSource(GameFiles& files, const TextureSetSource& source,
                          std::vector<uint8_t>& bytes, std::string& error) {
    if (!source.imgEntry.empty()) {
        return files.ReadImgEntry(source.imgEntry, bytes, error);
    }
    return files.ReadLooseFile(source.legacyTxd, bytes, error);
}

}
