#include "registry/ide_lines.h"

#include "registry/ide_columns.h"
#include "registry/ped_ide_line.h"
#include "registry/vehicle_ide_line.h"

#include <cstdio>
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

// CFileLoader::LoadObject (0x5B3C60) and LoadTimeObject (0x5B3DE0) read a
// draw distance below 4 in the short form as the mesh count of the
// mesh-count form, so such a distance goes into that form with one mesh.
constexpr double kShortFormMinimum = 4.0;

bool DrawDistance(const core::JsonValue& manifest, double& distance, std::string& column,
                  std::string& error) {
    if (!RequireNumber(manifest, "drawDistance", distance, error)) {
        return false;
    }
    column = FormatNumber(distance);
    return true;
}

// The named bits plus legacyFlags, the bits no name covers, as stored. A
// named bit in legacyFlags fails: the checks of validate read the names.
bool FlagColumn(const core::JsonValue& manifest, const NamedBit* table, size_t count,
                uint32_t& flags, std::string& error) {
    if (!NamesToBits(manifest.Find("flags"), table, count, flags, error)) {
        return false;
    }
    const auto legacy = static_cast<uint32_t>(manifest.NumberOr("legacyFlags", 0.0));
    for (size_t i = 0; i < count; ++i) {
        if ((legacy & table[i].bit) != 0) {
            char bit[16] = {};
            std::snprintf(bit, sizeof(bit), "0x%X", table[i].bit);
            error = std::string("legacyFlags holds bit ") + bit + ", which flags names " +
                    table[i].name + "; give it in flags";
            return false;
        }
    }
    flags |= legacy;
    return true;
}

bool ObjectTail(const core::JsonValue& manifest, bool timed, std::string& tail,
                std::string& error) {
    double distance = 0.0;
    std::string column;
    uint32_t flags = 0;
    if (!DrawDistance(manifest, distance, column, error) ||
        !FlagColumn(manifest, kObjectFlags, std::size(kObjectFlags), flags, error)) {
        return false;
    }
    tail = (distance < kShortFormMinimum ? "1 " : "") + column + " " + std::to_string(flags);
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
    double distance = 0.0;
    std::string column;
    uint32_t flags = 0;
    if (!DrawDistance(manifest, distance, column, error) ||
        !FlagColumn(manifest, kBaseFlags, std::size(kBaseFlags), flags, error)) {
        return false;
    }
    tail = AnimationBlockColumn(manifest, "animationBlock") + " " + column + " " +
           std::to_string(flags);
    return true;
}

// weap: animation block, the unread mesh count 1, draw distance and the
// unread flags column.
bool WeaponTail(const core::JsonValue& manifest, std::string& tail, std::string& error) {
    double distance = 0.0;
    std::string column;
    if (!DrawDistance(manifest, distance, column, error)) {
        return false;
    }
    tail = AnimationBlockColumn(manifest, "animationBlock") + " 1 " + column + " 0";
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
