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

// The ID ConvertDataToGameUnits sees while it converts a record without a
// base line: its bike range (162-174) gives two-wheelers their reverse speed.
constexpr int32_t kBikeConversionId = game::kFirstBikeHandling;
// Vanilla vehicle model IDs.
constexpr int32_t kFirstVehicleModel = 400;
constexpr int32_t kLastVehicleModel = 611;

struct Assignment {
    HandlingSet set;
    bool hasCar = false;
    // A column group came from the manifest.
    bool fromManifest = false;
};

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

bool SameCar(const game::HandlingRecord& a, const game::HandlingRecord& b) {
    return CarDifference(a, b) < 0;
}

template <typename Record>
bool SameValues(const Record& a, const Record& b) {
    return std::memcmp(reinterpret_cast<const uint8_t*>(&a) + sizeof(int32_t),
                       reinterpret_cast<const uint8_t*>(&b) + sizeof(int32_t),
                       sizeof(Record) - sizeof(int32_t)) == 0;
}

void Report(const registry::Asset& asset, const char* part, const std::string& error) {
    core::Log("limits: %s: %s; %s", asset.path.c_str(), error.c_str(),
              part ? part : "the car line comes from the base line");
}

// Takes one sub-record from the manifest (converted by `convert` when set)
// or, when the manifest has none or a broken one, from the base line.
template <typename Record, typename ReadFunction>
bool TakePart(const registry::Asset& asset, const core::JsonValue& handling, ReadFunction read,
              const Record* base, uintptr_t convert, int32_t conversionId, Record& out,
              bool& fromManifest) {
    std::string error;
    const HandlingValues values = read(handling, out, error);
    if (values == HandlingValues::kComplete) {
        out.id = conversionId;
        if (convert != 0) {
            Convert(convert, &out);
        }
        fromManifest = fromManifest || !base || !SameValues(out, *base);
        return true;
    }
    if (values == HandlingValues::kIncomplete) {
        Report(asset, "the base line's values are used", error);
    }
    if (base) {
        out = *base;
        return true;
    }
    return false;
}

int32_t ConversionId(int32_t baseId, const std::string& vehicleType) {
    if (baseId >= 0) {
        return baseId;
    }
    const bool twoWheeler = vehicleType == "bike" || vehicleType == "bmx" || vehicleType == "quad";
    return twoWheeler ? kBikeConversionId : 0;
}

bool Build(const registry::Asset& asset, const core::JsonValue& handling, int32_t baseId,
           int32_t conversionId, Assignment& result) {
    const game::HandlingRecord* baseCar = CarHandling(baseId);
    std::string error;
    const HandlingValues car = ReadCarHandling(handling, result.set.car, error);
    if (car == HandlingValues::kComplete) {
        result.set.car.id = conversionId;
        Convert(game::kConvertDataToGameUnits.address, &result.set.car);
        result.fromManifest = !baseCar || !SameCar(result.set.car, *baseCar);
    } else if (baseCar) {
        if (car == HandlingValues::kIncomplete) {
            Report(asset, nullptr, error);
        }
        result.set.car = *baseCar;
    } else {
        core::Log("limits: %s: %s and there is no base line; it keeps the %s record",
                  asset.path.c_str(), car == HandlingValues::kAbsent ? "handling has no car columns"
                                                                     : error.c_str(),
                  asset.handlingName.c_str());
        return false;
    }
    result.set.hasBike =
        TakePart(asset, handling, ReadBikeHandling, BikeHandling(baseId),
                 game::kConvertBikeDataToGameUnits.address, conversionId, result.set.bike,
                 result.fromManifest);
    result.set.hasFlying = TakePart(asset, handling, ReadFlyingHandling, FlyingHandling(baseId),
                                    0, conversionId, result.set.flying, result.fromManifest);
    result.set.hasBoat = TakePart(asset, handling, ReadBoatHandling, BoatHandling(baseId), 0,
                                  conversionId, result.set.boat, result.fromManifest);
    return true;
}

// The base line: legacyName when it names a handling.cfg line, else the
// line the basedOn parent uses.
int32_t BaseLine(const registry::Asset& asset, const core::JsonValue& handling) {
    const int32_t named = VanillaHandlingId(handling.StringOr("legacyName", ""));
    if (named >= 0 || asset.parentId < 0) {
        return named;
    }
    return ModelHandlingId(asset.parentId);
}

void SetModelHandlingId(int32_t modelId, int32_t handlingId) {
    auto* modelInfo = static_cast<uint8_t*>(game::ModelInfo(modelId));
    *reinterpret_cast<int16_t*>(modelInfo + game::kModelInfoHandlingId) =
        static_cast<int16_t>(handlingId);
}

struct Added {
    int32_t modelId;
    int32_t fallback;
};

// Gives a vehicle its own records under the next free handling ID; without
// one it keeps its IDE column's line.
void UseOwnRecords(const registry::Asset& asset, const Assignment& result, int32_t fallback,
                   std::vector<Added>& added) {
    const int32_t modelId = asset.Id();
    const int32_t handlingId = AddHandlingSet(result.set);
    if (handlingId < 0) {
        core::Log("limits: %s: no handling ID left for its own records; it uses %s",
                  asset.path.c_str(), asset.handlingName.c_str());
        return;
    }
    SetModelHandlingId(modelId, handlingId);
    added.push_back({modelId, fallback});
    core::Log("limits: %s: handling ID %d from asset.json (mass %.1f, top speed %.4f, "
              "traction %.3f%s%s%s)",
              asset.path.c_str(), handlingId, result.set.car.mass, result.set.car.maxVelocity,
              result.set.car.tractionMultiplier, result.set.hasBike ? ", bike" : "",
              result.set.hasFlying ? ", flying" : "", result.set.hasBoat ? ", boat" : "");
}

// The vanilla vehicle models whose IDE line names a handling line.
int LineUsers(int32_t handlingId) {
    int users = 0;
    for (int32_t modelId = kFirstVehicleModel; modelId <= kLastVehicleModel; ++modelId) {
        users += ModelHandlingId(modelId) == handlingId ? 1 : 0;
    }
    return users;
}

// A vehicle with a vanilla ID: the manifest's groups over its own handling.cfg
// line. Records equal to the line's change nothing. Others are written over
// the line when no other model uses it and it has a record of every group;
// else the vehicle gets its own records, as a new vehicle does, so the other
// users of the line keep its values.
void AssignVanilla(const registry::Asset& asset, std::vector<Added>& added) {
    const int32_t line = ModelHandlingId(asset.Id());
    core::JsonValue manifest;
    const core::JsonValue* handling = nullptr;
    if (line < 0 || line >= game::kVehicleHandlingCount || !ReadManifest(asset, manifest) ||
        !(handling = manifest.Find("handling"))) {
        return;
    }
    Assignment result;
    if (!Build(asset, *handling, line, line, result) || !result.fromManifest) {
        return;
    }
    if (LineUsers(line) == 1 && ReplaceVanillaHandling(line, result.set)) {
        core::Log("limits: %s: asset.json handling written over the %s line (mass %.1f, top "
                  "speed %.4f, traction %.3f)",
                  asset.path.c_str(), asset.handlingName.c_str(), result.set.car.mass,
                  result.set.car.maxVelocity, result.set.car.tractionMultiplier);
        return;
    }
    UseOwnRecords(asset, result, line, added);
}

void AssignOne(const registry::Asset& asset, std::vector<Added>& added) {
    const int32_t modelId = asset.Id();
    const int32_t fallback = ModelHandlingId(modelId);
    core::JsonValue manifest;
    const core::JsonValue* handling = nullptr;
    if (fallback < 0 || !ReadManifest(asset, manifest) ||
        !(handling = manifest.Find("handling"))) {
        core::Log("limits: %s: asset.json cannot be read again; handling stays %s",
                  asset.path.c_str(), asset.handlingName.c_str());
        return;
    }
    const int32_t baseId = BaseLine(asset, *handling);
    Assignment result;
    if (!Build(asset, *handling, baseId, ConversionId(baseId, asset.vehicleType), result)) {
        return;
    }
    if (!result.fromManifest && baseId >= 0) {
        SetModelHandlingId(modelId, baseId);
        core::Log("limits: %s: handling ID %d, the base line's records", asset.path.c_str(),
                  baseId);
        return;
    }
    UseOwnRecords(asset, result, fallback, added);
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
        Assignment rebuilt;
        if (id < 0 || !Build(asset, *handling, -1, id, rebuilt)) {
            continue;
        }
        ++checked;
        const bool same = SameCar(rebuilt.set.car, *CarHandling(id)) &&
                          (!BikeHandling(id) || SameValues(rebuilt.set.bike, *BikeHandling(id))) &&
                          (!FlyingHandling(id) ||
                           SameValues(rebuilt.set.flying, *FlyingHandling(id))) &&
                          (!BoatHandling(id) || SameValues(rebuilt.set.boat, *BoatHandling(id)));
        identical += same ? 1 : 0;
        if (!same) {
            core::Log("limits: %s: asset.json handling differs from handling.cfg %s (car "
                      "record byte %d)",
                      asset.path.c_str(), asset.handlingName.c_str(),
                      CarDifference(rebuilt.set.car, *CarHandling(id)));
        }
    }
    core::Log("limits: handling of %d of %d vanilla vehicles rebuilt bit for bit", identical,
              checked);
}

}  // namespace

void AssignNewHandling(const registry::Content& content) {
    if (!core::VerifyPattern(game::kConvertDataToGameUnits) ||
        !core::VerifyPattern(game::kConvertBikeDataToGameUnits)) {
        core::Log("limits: new vehicles use handling.cfg lines");
        return;
    }
    if constexpr (core::kDebugBuild) {
        CheckVanillaHandling(content);
    }
    std::vector<Added> added;
    // Vanilla lines change first: a new vehicle's base line may be one of them.
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (asset.type == registry::AssetType::kVehicle && !asset.newId && !asset.ids.empty() &&
            game::ModelInfo(asset.Id())) {
            AssignVanilla(asset, added);
        }
    }
    for (const registry::Asset& asset : content.assets.Assets()) {
        if (asset.type == registry::AssetType::kVehicle && asset.newId && !asset.ids.empty() &&
            game::ModelInfo(asset.Id())) {
            AssignOne(asset, added);
        }
    }
    if (!added.empty() && !ActivateHandlingSets()) {
        for (const Added& vehicle : added) {
            SetModelHandlingId(vehicle.modelId, vehicle.fallback);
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
