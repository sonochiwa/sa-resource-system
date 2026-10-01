#include "limits/new_handling.h"

#include "core/file.h"
#include "core/json.h"
#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "game/game_api.h"
#include "game/handling_addresses.h"
#include "limits/handling_table.h"
#include "limits/handling_values.h"

#include <cstring>
#include <string>
#include <vector>

namespace limits {
namespace {

using ConvertFunction = void(__thiscall*)(void*, void*);

int32_t VanillaHandlingId(const std::string& name) {
    if (name.empty() || name.size() >= game::kHandlingNameSize) {
        return -1;
    }
    const auto* names = reinterpret_cast<const char*>(game::kHandlingNames);
    for (int32_t id = 0; id < game::kVehicleHandlingCount; ++id) {
        if (std::strcmp(names + id * game::kHandlingNameSize, name.c_str()) == 0) {
            return id;
        }
    }
    return -1;
}

bool ReadManifest(const registry::Asset& asset, core::JsonValue& manifest) {
    std::vector<uint8_t> bytes;
    std::string error;
    return core::ReadWholeFile(asset.directory + L"\\asset.json", bytes) &&
           core::ParseJson(reinterpret_cast<const char*>(bytes.data()), bytes.size(), manifest,
                           error) &&
           manifest.IsObject();
}

void Convert(uintptr_t function, void* record) {
    reinterpret_cast<ConvertFunction>(function)(reinterpret_cast<void*>(game::kHandlingManager),
                                                record);
}

// The offset of the first differing byte, -1 for none; the ID and the
// padding the parser never writes are not compared.
int32_t CarDifference(const game::HandlingRecord& a, const game::HandlingRecord& b) {
    game::HandlingRecord left = a;
    game::HandlingRecord right = b;
    left.id = right.id = 0;
    for (const auto& padding : game::kHandlingPadding) {
        std::memset(reinterpret_cast<uint8_t*>(&left) + padding[0], 0, padding[1]);
        std::memset(reinterpret_cast<uint8_t*>(&right) + padding[0], 0, padding[1]);
    }
    const auto* leftBytes = reinterpret_cast<const uint8_t*>(&left);
    const auto* rightBytes = reinterpret_cast<const uint8_t*>(&right);
    for (size_t i = 0; i < sizeof(left); ++i) {
        if (leftBytes[i] != rightBytes[i]) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

template <typename Record>
bool SameValues(const Record& a, const Record& b) {
    return std::memcmp(reinterpret_cast<const uint8_t*>(&a) + sizeof(int32_t),
                       reinterpret_cast<const uint8_t*>(&b) + sizeof(int32_t),
                       sizeof(Record) - sizeof(int32_t)) == 0;
}

// One group: the manifest's, converted as cHandlingDataMgr converts a line
// of the line's ID (convert 0 for groups it does not convert), or the
// line's record when the manifest leaves the group out. The registry
// rejected manifests with an incomplete group, so kIncomplete means the file
// changed since the scan.
template <typename Record, typename ReadFunction>
bool TakeGroup(const core::JsonValue& handling, ReadFunction read, const Record* line,
               uintptr_t convert, int32_t lineId, Record& out, bool& has) {
    std::string error;
    switch (read(handling, out, error)) {
    case HandlingValues::kComplete:
        out.id = lineId;
        if (convert != 0) {
            Convert(convert, &out);
        }
        has = true;
        return true;
    case HandlingValues::kAbsent:
        has = line != nullptr;
        if (line) {
            out = *line;
        }
        return true;
    case HandlingValues::kIncomplete:
        break;
    }
    core::Log("limits: %s", error.c_str());
    return false;
}

// The records of a vehicle: its manifest's groups over the line its IDE
// column names (format.md 7.7).
bool Build(const core::JsonValue& handling, int32_t lineId, HandlingSet& set) {
    bool hasCar = false;
    return TakeGroup(handling, ReadCarHandling, CarHandling(lineId),
                     game::kConvertDataToGameUnits.address, lineId, set.car, hasCar) &&
           TakeGroup(handling, ReadBikeHandling, BikeHandling(lineId),
                     game::kConvertBikeDataToGameUnits.address, lineId, set.bike, set.hasBike) &&
           TakeGroup(handling, ReadFlyingHandling, FlyingHandling(lineId), 0, lineId, set.flying,
                     set.hasFlying) &&
           TakeGroup(handling, ReadBoatHandling, BoatHandling(lineId), 0, lineId, set.boat,
                     set.hasBoat);
}

void SetModelHandlingId(int32_t modelId, int32_t handlingId) {
    auto* modelInfo = static_cast<uint8_t*>(game::ModelInfo(modelId));
    *reinterpret_cast<int16_t*>(modelInfo + game::kModelInfoHandlingId) =
        static_cast<int16_t>(handlingId);
}

struct Added {
    int32_t modelId;
    int32_t line;
};

// Builds a vehicle's records as the registry decided (HandlingUse): written
// over its line, or stored under the next added handling ID.
void Assign(const registry::Asset& asset, std::vector<Added>& added) {
    const int32_t modelId = asset.Id();
    const int32_t line = ModelHandlingId(modelId);
    core::JsonValue manifest;
    const core::JsonValue* handling = nullptr;
    HandlingSet set;
    if (line < 0 || line >= game::kVehicleHandlingCount || !ReadManifest(asset, manifest) ||
        !(handling = manifest.Find("handling")) || !Build(*handling, line, set)) {
        core::Log("limits: %s: asset.json cannot be read again; handling stays %s",
                  asset.path.c_str(), asset.handlingName.c_str());
        return;
    }
    if (asset.handlingUse == registry::HandlingUse::kWriteLine) {
        if (ReplaceVanillaHandling(line, set)) {
            core::Log("limits: %s: asset.json handling written over the %s line (mass %.1f, "
                      "top speed %.4f, traction %.3f)",
                      asset.path.c_str(), asset.handlingName.c_str(), set.car.mass,
                      set.car.maxVelocity, set.car.tractionMultiplier);
        }
        return;
    }
    const int32_t handlingId = AddHandlingSet(set);
    if (handlingId < 0) {
        core::Log("limits: %s: the handling hooks are missing; it uses %s", asset.path.c_str(),
                  asset.handlingName.c_str());
        return;
    }
    SetModelHandlingId(modelId, handlingId);
    added.push_back({modelId, line});
    core::Log("limits: %s: handling ID %d from asset.json over %s (mass %.1f, top speed %.4f, "
              "traction %.3f%s%s%s)",
              asset.path.c_str(), handlingId, asset.handlingName.c_str(), set.car.mass,
              set.car.maxVelocity, set.car.tractionMultiplier, set.hasBike ? ", bike" : "",
              set.hasFlying ? ", flying" : "", set.hasBoat ? ", boat" : "");
}

// Debug builds: every vanilla vehicle's asset.json must rebuild its
// handling.cfg records bit for bit, or the conversion above is wrong.
void CheckVanillaHandling(const registry::Content& content) {
    int checked = 0;
    int identical = 0;
    for (const registry::Asset& asset : content.assets.Assets()) {
        core::JsonValue manifest;
        const core::JsonValue* handling = nullptr;
        if (asset.type != registry::AssetType::kVehicle || asset.newId ||
            !ReadManifest(asset, manifest) || !(handling = manifest.Find("handling"))) {
            continue;
        }
        const int32_t id = VanillaHandlingId(asset.handlingName);
        HandlingSet rebuilt;
        if (id < 0 || !Build(*handling, id, rebuilt)) {
            continue;
        }
        ++checked;
        const bool same = CarDifference(rebuilt.car, *CarHandling(id)) < 0 &&
                          (!BikeHandling(id) || SameValues(rebuilt.bike, *BikeHandling(id))) &&
                          (!FlyingHandling(id) ||
                           SameValues(rebuilt.flying, *FlyingHandling(id))) &&
                          (!BoatHandling(id) || SameValues(rebuilt.boat, *BoatHandling(id)));
        identical += same ? 1 : 0;
        if (!same) {
            core::Log("limits: %s: asset.json handling differs from handling.cfg %s (car "
                      "record byte %d)",
                      asset.path.c_str(), asset.handlingName.c_str(),
                      CarDifference(rebuilt.car, *CarHandling(id)));
        }
    }
    core::Log("limits: handling of %d of %d vanilla vehicles rebuilt bit for bit", identical,
              checked);
}

}  // namespace

void AssignNewHandling(const registry::Content& content) {
    if (!core::VerifyPattern(game::kConvertDataToGameUnits) ||
        !core::VerifyPattern(game::kConvertBikeDataToGameUnits)) {
        core::Log("limits: vehicles use their handling.cfg lines");
        return;
    }
    if constexpr (core::kDebugBuild) {
        CheckVanillaHandling(content);
    }
    std::vector<Added> added;
    // Lines change first: a vehicle that gets records of its own may build
    // over one of them.
    for (const registry::HandlingUse use :
         {registry::HandlingUse::kWriteLine, registry::HandlingUse::kOwn}) {
        for (const registry::Asset& asset : content.assets.Assets()) {
            if (asset.type == registry::AssetType::kVehicle && !asset.ids.empty() &&
                asset.handlingUse == use && game::ModelInfo(asset.Id())) {
                Assign(asset, added);
            }
        }
    }
    if (!added.empty() && !ActivateHandlingSets()) {
        for (const Added& vehicle : added) {
            SetModelHandlingId(vehicle.modelId, vehicle.line);
        }
    }
}

int32_t ModelHandlingId(int32_t modelId) {
    void* modelInfo = modelId >= 0 ? game::ModelInfo(modelId) : nullptr;
    if (!modelInfo || !game::IsVehicleModel(modelInfo)) {
        return -1;
    }
    return static_cast<uint8_t*>(modelInfo)[game::kModelInfoHandlingId];
}

}  // namespace limits
