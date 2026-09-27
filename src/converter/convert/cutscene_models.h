#pragma once

#include "converter/convert/game_files.h"
#include "converter/convert/texture_library.h"
#include "converter/librw_session.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace convert {

// Directory of cutscene model assets below content/base.
constexpr const char* kCutsceneModelsDir = "cutscene/models";
constexpr const char* kCutsceneArchive = "models/cutscene.img";

// A model the game loads by name into a special or cutscene slot
// (CStreaming::RequestSpecialModel) that the ped converter does not cover.
struct NamedClumpSource {
    // Lower case, as the asset directory is named.
    std::string model;
    // The IMG archive of its DFF and same-name TXD, relative to the game
    // directory.
    std::string archive;
    // Logical directory of the asset's parent: cutscene/models or peds.
    std::string directory;
    bool hasTxd = false;
};

// The named clumps the converter writes (format.md 2.2): every DFF of
// models\cutscene.img without an IDE line, in directory order, then every
// DFF of models\gta3.img without an IDE line whose skinned clump lacks the
// stock ped hierarchy (the special characters with it are peds).
bool ListNamedClumps(const std::filesystem::path& gameDir, std::vector<NamedClumpSource>& clumps,
                     std::vector<std::string>& skipped, std::string& error);

// The archives named clumps come from, each opened once.
class NamedClumpArchives {
public:
    // The opened archive, or nullptr with the reason.
    GameFiles* For(const std::filesystem::path& gameDir, const std::string& archive,
                   std::string& error);

private:
    std::map<std::string, GameFiles> archives;
};

struct NamedClumpConversion {
    std::filesystem::path glb;
    std::vector<std::string> looseTextures;
    std::vector<std::string> notes;
};

// Converts one named clump into <outDir>/content/base/<directory>/<model>/:
// asset.json (type clump, loadedByName), the glb (BuildClumpScene) with the
// textures its materials sample from the same-name TXD, and PNG files for
// that TXD's other textures.
bool ConvertNamedClump(GameFiles& archive, LibrwSession& session, const NamedClumpSource& source,
                       const std::filesystem::path& outDir, NamedClumpConversion& result,
                       std::string& error);

// The asset directory of a named clump.
std::filesystem::path NamedClumpDirectory(const std::filesystem::path& outDir,
                                          const NamedClumpSource& source);

// asset.json of a named clump.
std::string BuildNamedClumpManifest(const std::vector<const TextureImage*>& looseTextures);

}
