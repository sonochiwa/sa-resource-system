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
// Directory of the unskinned gta3.img DFFs without an IDE line, which the
// game can load only by name.
constexpr const char* kNamedObjectsDir = "objects/named";
constexpr const char* kCutsceneArchive = "models/cutscene.img";
// The archive of the parent dictionaries.
constexpr const char* kNamedClumpParentArchive = "models/gta3.img";

// A model the game loads by name into a special or cutscene slot
// (CStreaming::RequestSpecialModel) that the ped converter does not cover.
struct NamedClumpSource {
    // Lower case, as the asset directory is named.
    std::string model;
    // The IMG archive of its DFF and same-name TXD, relative to the game
    // directory.
    std::string archive;
    // Logical directory of the asset's parent: cutscene/models, peds or
    // objects/named.
    std::string directory;
    bool hasTxd = false;
    // The txdp parent chain of its dictionary (data\txdcut.ide makes the
    // cutscene cars' dictionaries children of the vehicles'), nearest first,
    // ending before vehicle.txd, which only vehicles search.
    std::vector<std::string> parentTxds;
};

// The named clumps the converter writes (format.md 9.3): every DFF of
// models\cutscene.img without an IDE line, in directory order, then every
// DFF of models\gta3.img without an IDE line whose skinned clump lacks the
// stock ped hierarchy (the special characters with it are peds), then the
// unskinned gta3.img DFFs without an IDE line (objects/named).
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

// The textures a named clump's materials find at runtime: its own TXD, then
// the TXDs of its parent chain (read from models\gta3.img). ownCount is the
// number of the own TXD's textures, which come first.
bool LoadNamedClumpTextures(GameFiles& archive, GameFiles& parents, LibrwSession& session,
                            const NamedClumpSource& source, TextureDictionary& textures,
                            size_t& ownCount, std::string& error);

// Converts one named clump into <outDir>/content/base/<directory>/<model>/:
// asset.json (type clump, loadedByName), the glb (BuildClumpScene) with the
// textures its materials sample from the same-name TXD and its parents
// (copied in, so the dictionary finds them itself), vehicle.txd names as uri
// references to the shared vehicle textures, which the loader leaves out of
// the dictionary as the game finds none of them, and PNG files for the own
// TXD's other textures.
bool ConvertNamedClump(GameFiles& archive, GameFiles& parents, LibrwSession& session,
                       const TextureDictionary& vehicleTextures, const NamedClumpSource& source,
                       const std::filesystem::path& outDir, NamedClumpConversion& result,
                       std::string& error);

// The relative uri of the shared vehicle textures from a named clump's glb.
std::string SharedVehicleUri(const NamedClumpSource& source);

// The asset directory of a named clump.
std::filesystem::path NamedClumpDirectory(const std::filesystem::path& outDir,
                                          const NamedClumpSource& source);

// asset.json of a named clump.
std::string BuildNamedClumpManifest(const std::vector<const TextureImage*>& looseTextures);

}
