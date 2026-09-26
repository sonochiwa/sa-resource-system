#include "registry/ped_ide_line.h"

#include "registry/ide_columns.h"

#include <cstdio>
#include <iterator>

namespace registry {
namespace {

constexpr NamedBit kCarGroups[] = {
    {"normal", 0x1},       {"poorFamily", 0x2},   {"richFamily", 0x4},  {"executive", 0x8},
    {"worker", 0x10},      {"big", 0x20},         {"taxi", 0x40},       {"moped", 0x80},
    {"motorbike", 0x100},  {"leisureBoat", 0x200}, {"workerBoat", 0x400}, {"bicycle", 0x800},
    {"onFoot", 0x1000},
};

constexpr NamedBit kPedFlags[] = {{"buysDrugs", 0x1}};

// peds.ide radio value v is station v + 1 (eRadioID); the names follow v.
constexpr const char* kRadioNames[] = {
    "playbackFm", "kRose",  "kDst",     "bounceFm",    "sfUr", "radioLosSantos", "radioX",
    "csr",        "kJahWest", "masterSounds", "wctr", "userTracks", "off",
};

std::string Hex(uint32_t value) {
    char text[16];
    std::snprintf(text, sizeof(text), "%x", value);
    return text;
}

bool RadioColumns(const core::JsonValue& manifest, std::string& columns, std::string& error) {
    const core::JsonValue* radio = manifest.Find("radio");
    if (!radio || radio->Items().size() != 2) {
        error = "radio must list two stations";
        return false;
    }
    columns.clear();
    for (const core::JsonValue& station : radio->Items()) {
        const int index =
            IndexOfName(station.AsString(""), kRadioNames, std::size(kRadioNames));
        if (index < 0) {
            error = "unknown radio station " + station.AsString("");
            return false;
        }
        columns += (columns.empty() ? "" : " ") + std::to_string(index);
    }
    return true;
}

}  // namespace

bool BuildPedTail(const core::JsonValue& manifest, std::string& tail, std::string& error) {
    std::string pedType;
    std::string statType;
    std::string animGroup;
    const core::JsonValue* voice = manifest.Find("voice");
    if (!RequireString(manifest, "pedType", pedType, error) ||
        !RequireString(manifest, "statType", statType, error) ||
        !RequireString(manifest, "animGroup", animGroup, error)) {
        return false;
    }
    if (!voice || !voice->IsObject()) {
        error = "missing voice";
        return false;
    }
    uint32_t carGroups = 0;
    uint32_t flags = 0;
    std::string radio;
    if (!NamesToBits(manifest.Find("carsCanDrive"), kCarGroups, std::size(kCarGroups), carGroups,
                     error) ||
        !NamesToBits(manifest.Find("flags"), kPedFlags, std::size(kPedFlags), flags, error) ||
        !RadioColumns(manifest, radio, error)) {
        return false;
    }
    const std::string block = AnimationBlockColumn(manifest, "animationBlock");
    if (block.size() > 11) {
        error = "animationBlock longer than the 11 characters peds.ide reads";
        return false;
    }
    tail = pedType + " " + statType + " " + animGroup + " " + Hex(carGroups) + " " + Hex(flags) +
           " " + block + " " + radio + " " + voice->StringOr("type", "PED_TYPE_GEN") + " " +
           voice->StringOr("min", "VOICE_GEN_MALE01") + " " +
           voice->StringOr("max", "VOICE_GEN_MALE01");
    return true;
}

}  // namespace registry
