#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// The model definitions of every IDE file the game loads (data\default.dat,
// then data\gta.dat), replayed the way CFileLoader builds the model infos:
// definitions in load order, the model info each ID ends up with, the
// day/night pairs CTimeInfo::FindOtherTimeModel links, the texture
// dictionary parents of txdp sections and the upgrade parts of
// data\carmods.dat.
namespace convert {

enum class ObjectKind {
    Object,
    TimedObject,
    AnimatedObject,
    Clump,
    Weapon,
    Vehicle,
    Ped,
};

struct ModelDefinition {
    int32_t id = -1;
    // The model name as the IDE writes it; the engine compares it
    // case-insensitively.
    std::string name;
    std::string lower;
    std::string txd;
    ObjectKind kind = ObjectKind::Object;
    // IDE file relative to the game directory, lower case, forward slashes.
    std::string ideFile;
    // The IDE file stem in lower case, e.g. "lan" or "gen_int1".
    std::string area;
    float drawDistance = 0.0f;
    // The drawDist column was below 4, so the engine read the legacy form
    // with a mesh count and up to three draw distances.
    bool legacyForm = false;
    uint32_t flags = 0;
    int timeOn = 0;
    int timeOff = 24;
    // anim and weap: the animation file column ("null" for none).
    std::string animFile;
    // tobj: the model the engine pairs with this one, or -1.
    int32_t otherTimeModel = -1;
    // carmods.dat names the model and CAtomicModelInfo::SetupVehicleUpgradeFlags
    // knows its name prefix, so the engine makes it a vehicle upgrade part
    // (CarMod, common vehicle dictionary). CVehicleModelInfo::LoadVehicleUpgrades
    // is the only caller: a model carmods.dat never names stays ordinary.
    bool vehicleUpgrade = false;
    // Order of definition across all IDE files.
    size_t loadOrder = 0;
};

class ModelCatalog {
public:
    bool Load(const std::filesystem::path& gameDir, std::string& error);

    // Every definition in load order; a later definition of an ID replaces
    // the earlier model info.
    const std::vector<ModelDefinition>& Definitions() const { return definitions; }
    // The definition that owns the model info of an ID, or nullptr.
    const ModelDefinition* ById(int32_t id) const;
    // The lowest ID whose model has this name (case-insensitive), as
    // CModelInfo::GetModelInfo(name) searches, or nullptr.
    const ModelDefinition* ByName(const std::string& name) const;
    // Lower-case child TXD to lower-case parent TXD.
    const std::map<std::string, std::string>& TxdParents() const { return txdParents; }
    // The dictionary chain the engine searches for a TXD: itself, then its parents.
    std::vector<std::string> TxdChain(const std::string& txd) const;
    // The dictionaries a model's textures are looked up in: its TXD chain,
    // with vehicle.txd first for a vehicle upgrade part, whose model info
    // uses the common vehicle dictionary (CFileLoader::LoadAtomicFile).
    std::vector<std::string> TextureSearch(const ModelDefinition& definition) const;
    const std::vector<std::string>& IdeFiles() const { return ideFiles; }
    // IDE 2dfx lines per model ID; the engine adds them from the IDE.
    const std::map<int32_t, size_t>& Ide2dEffects() const { return ide2dEffects; }

private:
    void ParseFile(const std::string& file, const std::vector<std::string>& lines);
    void AddDefinition(ModelDefinition definition);
    void MarkVehicleUpgrades(const std::vector<std::string>& carMods);

    std::vector<ModelDefinition> definitions;
    std::map<int32_t, size_t> byId;
    std::map<std::string, std::vector<int32_t>> idsByName;
    std::map<std::string, std::string> txdParents;
    std::vector<std::string> ideFiles;
    std::map<int32_t, size_t> ide2dEffects;
};

const char* ObjectKindName(ObjectKind kind);

}
