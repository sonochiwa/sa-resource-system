#pragma once

#include "converter/convert/collision_library.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/ipl_lods.h"
#include "converter/convert/object_archives.h"
#include "converter/convert/object_catalog.h"
#include "converter/convert/object_textures.h"
#include "converter/convert/upgrade_catalog.h"
#include "converter/librw_session.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace convert {

constexpr const char* kSharedTexturesDir = "textures/shared";

// Everything the conversion of world objects and weapons reads once: the IDE
// catalog, both model archives, the collision each model info ends up with,
// the IPL LOD links and the texture use counts of all converted models.
struct ObjectContext {
    std::filesystem::path gameDir;
    std::filesystem::path outDir;
    ModelCatalog catalog;
    ArchiveSet archives;
    CollisionLibrary collisions;
    IplLods lods;
    ObjectTextures textures;
    UpgradeCatalog upgrades;
    LibrwSession session;
    // Every model in scope, in catalog order.
    std::vector<const ModelDefinition*> models;
    // IDE lines of those kinds whose DFF is in neither archive.
    std::vector<const ModelDefinition*> withoutDff;
    // The skinned clumps among the models, written as clumps loaded by name
    // are (format.md 6.5) with their object manifest.
    std::vector<const ModelDefinition*> skinned;
    // Lower-case texture references of each model's DFF.
    std::map<int32_t, std::vector<std::string>> references;
};

bool OpenObjectContext(const std::filesystem::path& gameDir, const std::filesystem::path& outDir,
                       ObjectContext& context, std::string& error);

struct ObjectConversion {
    std::filesystem::path glb;
    std::vector<std::string> notes;
    size_t embeddedTextures = 0;
    size_t sharedTextures = 0;
    size_t looseTextures = 0;
};

// Converts one model into <outDir>/content/base/<asset path>/{asset.json,
// <model>.glb} plus, for weapons, the HUD icon and crosshair PNGs.
bool ConvertObject(ObjectContext& context, const ModelDefinition& definition,
                   ObjectConversion& result, std::string& error);

// The collision the engine gives the model: none for weapons and hier clumps
// (the IDE loader shares an engine model), else the COL entry bound to it,
// else the DFF collision chunk. Notes say which.
const formats::ColModel* ObjectCollision(const ObjectContext& context,
                                         const ModelDefinition& definition,
                                         const SourceModel& source,
                                         std::vector<std::string>& notes);

// Every texture the model's DFF references, decoded from the dictionary it
// resolves to; those of vehicle.txd go to vehicleTextures.
bool ReferencedTextures(ObjectContext& context, const ModelDefinition& definition,
                        TextureDictionary& textures, TextureDictionary& vehicleTextures,
                        std::string& error);

// Writes the shared textures of one dictionary to textures/shared/<txd>.
bool WriteSharedTextures(ObjectContext& context, const std::string& txd, size_t& written,
                         std::string& error);

// True when the model is one the conversion writes (timePair and lod name
// only such assets).
bool IsConverted(const ObjectContext& context, const ModelDefinition* definition);

// The directory of a model's asset under the output tree.
std::filesystem::path ObjectAssetDirectory(const std::filesystem::path& outDir,
                                           const ModelDefinition& definition);

}
