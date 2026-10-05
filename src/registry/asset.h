#pragma once

#include "core/json.h"
#include "vfs/asset_paths.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// One asset of the registry: an asset glb of the virtual file system, or a
// texture folder, after layer selection, validation and ID assignment.
namespace registry {

enum class AssetType : uint8_t {
    kObject,
    kTimedObject,
    kAnimatedObject,
    kVehicle,
    kPed,
    kWeapon,
    kClump,
    kClothing,
    kAnimationLibrary,
    kTextureSet,
    kUpgrade,
    kCount,
};

const char* TypeName(AssetType type);
bool ParseType(std::string_view name, AssetType& type);

// The type of an asset glb (format.md 3): its category folder's, and in
// objects the type its data names by its keys: timeOn or timeOff a timed
// object, animationBlock an animated object, drawDistance an object, none
// of them a clump.
AssetType TypeOf(vfs::AssetCategory category, const core::JsonValue& data);

// The IDE section whose line loader builds the model info of this type, or
// nullptr for types without a model ID.
const char* IdeSection(AssetType type);

// Model names are the engine's IDE names (format.md 2.3).
constexpr size_t kMaxModelName = 23;
// World objects bind their collision entry by name, and an entry stores at
// most 21 characters (collision::kMaxEntryName).
constexpr size_t kMaxWorldObjectName = 21;

// A lower layer's copy of an asset whose data reads: the model falls back
// to its glb when the selected copy's glb cannot be built (format.md 2.2).
struct LowerSource {
    uint32_t layer = 0;
    std::string layerName;
    std::wstring directory;
    std::wstring glbPath;
    uint64_t glbSize = 0;
    uint64_t glbWriteTime = 0;
};

// The column groups of a vehicle's handling: the car line and the '!',
// '$' and '%' lines of handling.cfg (format.md 7.7).
enum class HandlingGroup : uint8_t { kCar, kBike, kFlying, kBoat, kCount };

// Which groups an asset's handling holds, each with a digest of its values
// as the handling.cfg line parser stores them.
struct HandlingDigests {
    uint8_t present = 0;
    uint64_t values[static_cast<size_t>(HandlingGroup::kCount)] = {};

    bool Has(HandlingGroup group) const {
        return (present & (1u << static_cast<uint32_t>(group))) != 0;
    }
};

// Where a vehicle's handling records come from (format.md 7.7).
enum class HandlingUse : uint8_t {
    // The handling.cfg line its IDE column names, unchanged.
    kLine,
    // Its groups written over that line, which no other vehicle
    // uses.
    kWriteLine,
    // Records of its own under one of the added handling IDs.
    kOwn,
};

// The data of a vehicle upgrade part (format.md 7.4).
struct UpgradePart {
    std::string slot;
    // Asset paths of the vehicles that take the part besides those whose
    // upgrades list names it.
    std::vector<std::string> vehicles;
    std::string linked;
    // Wheel set and position in it; -1 without a position.
    std::vector<std::pair<int, int>> wheelSets;
    bool sold = false;
    int32_t price = 0;
    std::string nameTag;
    std::string name;
    std::vector<std::string> garages;
};

struct Asset {
    // Logical path in the case found on disk, and its comparison key.
    std::string path;
    std::string key;
    // The last path segment: the engine model name.
    std::string modelName;
    AssetType type = AssetType::kObject;

    // The engine model ID; none for clothing, libraries, texture sets and
    // models loaded by name.
    std::vector<int32_t> ids;
    // True when the ID came from mods\ids.json or the allocator.
    bool newId = false;
    bool loadedByName = false;

    uint32_t layer = 0;
    std::string layerName;
    std::wstring directory;
    // The model glb; empty for texture sets.
    std::wstring glbPath;
    uint64_t glbSize = 0;
    uint64_t glbWriteTime = 0;
    // Lower layers' copies with a glb, highest first.
    std::vector<LowerSource> lower;

    // The IDE columns after the texture dictionary column.
    std::string ideTail;
    // textureDictionary; empty means the model's own name, or the
    // vanilla dictionary when the asset replaces a vanilla IDE line.
    std::string textureDictionary;
    // basedOn: the asset whose engine behaviour a new model copies.
    std::string basedOn;
    int32_t parentId = -1;

    // Vehicles. handlingName is the line of the IDE column: legacyName, or
    // for a new vehicle without one the line of its basedOn vehicle.
    std::string vehicleType;
    std::string handlingName;
    HandlingDigests handling;
    // The base layer's copy of the same path, which holds the handling.cfg
    // line it names as the converter read it; the selected copy's for other
    // paths.
    std::string baseHandlingName;
    HandlingDigests baseHandling;
    HandlingUse handlingUse = HandlingUse::kLine;
    std::vector<std::vector<int>> colors;
    std::vector<std::string> upgrades;
    int paintjobs = 0;

    // Vehicle upgrade parts.
    UpgradePart upgrade;

    // Animation libraries.
    bool preload = false;
    bool cutscene = false;

    int32_t Id() const { return ids.empty() ? -1 : ids.front(); }
};

}  // namespace registry
