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

const char* IdeSection(AssetType type) {
    const size_t index = static_cast<size_t>(type);
    return index < static_cast<size_t>(AssetType::kCount) ? kTypes[index].ideSection : nullptr;
}

}  // namespace registry
