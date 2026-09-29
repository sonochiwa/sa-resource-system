#include "registry/ide_lines.h"

#include "registry/ide_columns.h"
#include "registry/ped_ide_line.h"
#include "registry/vehicle_ide_line.h"

#include <iterator>

namespace registry {
namespace {

// IDE flag bits CFileLoader::SetAtomicModelInfoFlags reads (asset schema
// objectFlag).
constexpr NamedBit kObjectFlags[] = {
    {"road", 0x1},
    {"drawLast", 0x4},
    {"additive", 0x8},
    {"noZBufferWrite", 0x40},
    {"dontReceiveShadows", 0x80},
    {"glassType1", 0x200},
    {"glassType2", 0x400},
    {"garageDoor", 0x800},
    {"damageable", 0x1000},
    {"tree", 0x2000},
    {"palm", 0x4000},
    {"doesNotCollideWithFlyer", 0x8000},
    {"specialUnknown", 0x80000},
    {"tag", 0x100000},
    {"disableBackfaceCulling", 0x200000},
    {"breakableStatue", 0x400000},
};

// The render flags every model type reads (SetBaseModelInfoFlags).
constexpr NamedBit kBaseFlags[] = {
    {"drawLast", 0x4},
    {"additive", 0x8},
    {"noZBufferWrite", 0x40},
    {"dontReceiveShadows", 0x80},
    {"disableBackfaceCulling", 0x200000},
};

// IDE loaders take a draw distance below 4 for the legacy multi-mesh form.
constexpr double kMinDrawDistance = 4.0;

bool DrawDistance(const core::JsonValue& manifest, std::string& column, std::string& error) {
    double distance = 0.0;
    if (!RequireNumber(manifest, "drawDistance", distance, error)) {
        return false;
    }
    if (distance < kMinDrawDistance) {
        error = "drawDistance below 4";
        return false;
    }
    column = FormatNumber(distance);
    return true;
}

bool ObjectTail(const core::JsonValue& manifest, bool timed, std::string& tail,
                std::string& error) {
    std::string distance;
    uint32_t flags = 0;
    if (!DrawDistance(manifest, distance, error) ||
        !NamesToBits(manifest.Find("flags"), kObjectFlags, std::size(kObjectFlags), flags,
                     error)) {
        return false;
    }
    tail = distance + " " + std::to_string(flags);
    if (timed) {
        double on = 0.0;
        double off = 0.0;
        if (!RequireNumber(manifest, "timeOn", on, error) ||
            !RequireNumber(manifest, "timeOff", off, error)) {
            return false;
        }
        tail += " " + std::to_string(static_cast<int>(on)) + " " +
                std::to_string(static_cast<int>(off));
    }
    return true;
}

bool AnimatedTail(const core::JsonValue& manifest, std::string& tail, std::string& error) {
    std::string distance;
    uint32_t flags = 0;
    if (!DrawDistance(manifest, distance, error) ||
        !NamesToBits(manifest.Find("flags"), kBaseFlags, std::size(kBaseFlags), flags, error)) {
        return false;
    }
    tail = AnimationBlockColumn(manifest, "animationBlock") + " " + distance + " " +
           std::to_string(flags);
    return true;
}

// weap: animation block, the unread mesh count 1, draw distance and the
// unread flags column.
bool WeaponTail(const core::JsonValue& manifest, std::string& tail, std::string& error) {
    std::string distance;
    if (!DrawDistance(manifest, distance, error)) {
        return false;
    }
    tail = AnimationBlockColumn(manifest, "animationBlock") + " 1 " + distance + " 0";
    return true;
}

}  // namespace

bool BuildIdeTail(const core::JsonValue& manifest, AssetType type, const IdLookup& lookup,
                  std::string& tail, std::string& error) {
    tail.clear();
    switch (type) {
    case AssetType::kObject:
    case AssetType::kUpgrade:
        return ObjectTail(manifest, false, tail, error);
    case AssetType::kTimedObject:
        return ObjectTail(manifest, true, tail, error);
    case AssetType::kAnimatedObject:
        return AnimatedTail(manifest, tail, error);
    case AssetType::kWeapon:
        return WeaponTail(manifest, tail, error);
    case AssetType::kVehicle:
        return BuildVehicleTail(manifest, lookup, tail, error);
    case AssetType::kPed:
        return BuildPedTail(manifest, tail, error);
    case AssetType::kClump:
        return true;
    default:
        error = std::string(TypeName(type)) + " has no IDE line";
        return false;
    }
}

std::string ComposeIdeLine(int32_t id, const std::string& modelName, const std::string& txd,
                           const std::string& tail) {
    std::string line = std::to_string(id) + " " + modelName + " " + txd;
    if (!tail.empty()) {
        line += " " + tail;
    }
    return line;
}

}  // namespace registry
