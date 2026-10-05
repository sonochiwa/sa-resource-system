#include "registry/asset.h"

#include <cstddef>

namespace registry {
namespace {

struct TypeInfo {
    AssetType type;
    const char* name;
    const char* ideSection;
};

constexpr TypeInfo kTypes[] = {
    {AssetType::kObject, "object", "objs"},
    {AssetType::kTimedObject, "timedObject", "tobj"},
    {AssetType::kAnimatedObject, "animatedObject", "anim"},
    {AssetType::kVehicle, "vehicle", "cars"},
    {AssetType::kPed, "ped", "peds"},
    {AssetType::kWeapon, "weapon", "weap"},
    {AssetType::kClump, "clump", "hier"},
    {AssetType::kClothing, "clothing", nullptr},
    {AssetType::kAnimationLibrary, "animationLibrary", nullptr},
    {AssetType::kTextureSet, "textureSet", nullptr},
    {AssetType::kUpgrade, "upgrade", "objs"},
};
static_assert(sizeof(kTypes) / sizeof(kTypes[0]) == static_cast<size_t>(AssetType::kCount));

}  // namespace

const char* TypeName(AssetType type) {
    const size_t index = static_cast<size_t>(type);
    return index < static_cast<size_t>(AssetType::kCount) ? kTypes[index].name : "unknown";
}

bool ParseType(std::string_view name, AssetType& type) {
    for (const TypeInfo& info : kTypes) {
        if (name == info.name) {
            type = info.type;
            return true;
        }
    }
    return false;
}

AssetType TypeOf(vfs::AssetCategory category, const core::JsonValue& data) {
    switch (category) {
    case vfs::AssetCategory::kVehicles: return AssetType::kVehicle;
    case vfs::AssetCategory::kUpgrades: return AssetType::kUpgrade;
    case vfs::AssetCategory::kPeds: return AssetType::kPed;
    case vfs::AssetCategory::kClothes: return AssetType::kClothing;
    case vfs::AssetCategory::kAnimations: return AssetType::kAnimationLibrary;
    case vfs::AssetCategory::kWeapons: return AssetType::kWeapon;
    case vfs::AssetCategory::kCutsceneModels: return AssetType::kClump;
    default: break;
    }
    if (data.Find("timeOn") || data.Find("timeOff")) {
        return AssetType::kTimedObject;
    }
    if (data.Find("animationBlock")) {
        return AssetType::kAnimatedObject;
    }
    return data.Find("drawDistance") ? AssetType::kObject : AssetType::kClump;
}

const char* IdeSection(AssetType type) {
    const size_t index = static_cast<size_t>(type);
    return index < static_cast<size_t>(AssetType::kCount) ? kTypes[index].ideSection : nullptr;
}

}  // namespace registry
