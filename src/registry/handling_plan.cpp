#include "registry/handling_plan.h"

#include "game/handling_addresses.h"
#include "limits/handling_values.h"

#include <map>
#include <set>

namespace registry {
namespace {

// Handling IDs pass through a byte and handling.cfg fills IDs 0-209, so 46
// vehicles can have records of their own (limits/handling_table.h).
constexpr size_t kAddedHandlingIds =
    static_cast<size_t>(game::kHandlingIdLimit - game::kVehicleHandlingCount);
constexpr size_t kGroupCount = static_cast<size_t>(HandlingGroup::kCount);
constexpr uint64_t kFnvOffset = 14695981039346656037ull;
constexpr uint64_t kFnvPrime = 1099511628211ull;

uint64_t Digest(const void* data, size_t size) {
    uint64_t value = kFnvOffset;
    const auto* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; ++i) {
        value = (value ^ bytes[i]) * kFnvPrime;
    }
    return value;
}

uint8_t Bit(size_t group) {
    return static_cast<uint8_t>(1u << group);
}

template <typename Record, typename Read>
bool ReadGroup(const core::JsonValue& handling, HandlingGroup group, Read read,
               HandlingDigests& digests, std::string& error) {
    Record record = {};
    std::string why;
    const limits::HandlingValues values = read(handling, record, why);
    if (values == limits::HandlingValues::kIncomplete) {
        error = why + "; a group of handling is written whole or left out";
        return false;
    }
    if (values == limits::HandlingValues::kComplete) {
        const auto index = static_cast<size_t>(group);
        digests.present |= Bit(index);
        digests.values[index] = Digest(&record, sizeof(record));
    }
    return true;
}

std::string Describe(const Asset& asset) {
    return asset.path + " (" + asset.layerName + ")";
}

// CBike::CBike and CQuadBike::CQuadBike read a bike record for the handling
// ID (game/handling_addresses.h kBikeIndexSites); handling.cfg has them only
// for IDs 162-174.
bool NeedsBikeRecord(const std::string& vehicleType) {
    return vehicleType == "bike" || vehicleType == "bmx" || vehicleType == "quad";
}

// True when a group of the asset holds values the line lacks or holds
// otherwise; groups the asset leaves out come from the line.
bool Differs(const HandlingDigests& asset, const HandlingDigests& line) {
    for (size_t g = 0; g < kGroupCount; ++g) {
        const auto group = static_cast<HandlingGroup>(g);
        if (asset.Has(group) && (!line.Has(group) || asset.values[g] != line.values[g])) {
            return true;
        }
    }
    return false;
}

HandlingDigests Merged(const HandlingDigests& line, const HandlingDigests& asset) {
    HandlingDigests result = line;
    for (size_t g = 0; g < kGroupCount; ++g) {
        if (asset.Has(static_cast<HandlingGroup>(g))) {
            result.present |= Bit(g);
            result.values[g] = asset.values[g];
        }
    }
    return result;
}

// A handling.cfg line of the content: the vehicles with vanilla IDs that
// name it, and its groups (from a base copy, then as a vehicle wrote over
// them).
struct Line {
    int users = 0;
    bool known = false;
    HandlingDigests values;
};

class Planner {
public:
    Planner(std::vector<Asset>& assets, std::vector<std::string>& notes)
        : assets_(assets), notes_(notes) {
        for (size_t i = 0; i < assets_.size(); ++i) {
            for (int32_t id : assets_[i].ids) {
                byId_[id] = i;
            }
        }
    }

    void Run() {
        PlanVanilla();
        PlanNew();
        LimitOwnRecords();
    }

private:
    bool IsVehicle(const Asset& asset, bool isNew) const {
        return asset.type == AssetType::kVehicle && !asset.ids.empty() && asset.newId == isNew;
    }

    void Reject(Asset& asset, const std::string& why) {
        notes_.push_back("error: " + Describe(asset) + ": " + why + "; the asset is absent");
        asset.ids.clear();
    }

    bool HasBikeRecord(Asset& asset, const Line& line) {
        if (!NeedsBikeRecord(asset.vehicleType) || asset.handling.Has(HandlingGroup::kBike) ||
            line.values.Has(HandlingGroup::kBike)) {
            return true;
        }
        Reject(asset, "a " + asset.vehicleType + " reads a bike record, which handling.cfg "
                          "line " + asset.handlingName + " lacks; give handling.bike");
        return false;
    }

    // A vehicle with a vanilla ID names its line: unchanged, written over
    // the line when no other vehicle uses it and the line has a record of
    // every group the asset gives, else records of its own.
    void PlanVanilla() {
        // The lines the base copies name, with their values; the registry
        // knows no other line of handling.cfg.
        for (const Asset& asset : assets_) {
            if (IsVehicle(asset, false) && !asset.baseHandlingName.empty()) {
                Line& line = lines_[asset.baseHandlingName];
                if (!line.known) {
                    line.known = true;
                    line.values = asset.baseHandling;
                }
            }
        }
        for (Asset& asset : assets_) {
            if (!IsVehicle(asset, false)) {
                continue;
            }
            if (asset.handlingName.empty()) {
                Reject(asset, "a vehicle with a vanilla ID needs handling.legacyName");
                continue;
            }
            ++lines_[asset.handlingName].users;
        }
        for (Asset& asset : assets_) {
            if (!IsVehicle(asset, false)) {
                continue;
            }
            Line& line = lines_[asset.handlingName];
            if (!line.known) {
                Reject(asset, "handling.legacyName " + asset.handlingName +
                                  " is no handling.cfg line the content's vehicles name");
                continue;
            }
            if (!HasBikeRecord(asset, line) || !Differs(asset.handling, line.values)) {
                continue;
            }
            if (line.users == 1 && (asset.handling.present & ~line.values.present) == 0) {
                asset.handlingUse = HandlingUse::kWriteLine;
                line.values = Merged(line.values, asset.handling);
            } else {
                asset.handlingUse = HandlingUse::kOwn;
            }
        }
    }

    // The name when it is a line the registry knows, else empty.
    std::string KnownLine(const std::string& name) const {
        const auto line = lines_.find(name);
        return line != lines_.end() && line->second.known ? name : std::string();
    }

    // The line a new vehicle builds on: its legacyName, else the line of
    // its basedOn vehicle, followed through new vehicles; empty for none or
    // an unknown one (a rejected vanilla parent keeps the line it named).
    std::string BaseLine(const Asset& asset) const {
        const Asset* current = &asset;
        std::set<int32_t> visited;
        while (visited.insert(current->Id()).second) {
            if (!current->handlingName.empty()) {
                return KnownLine(current->handlingName);
            }
            const auto parent = byId_.find(current->parentId);
            if (parent == byId_.end()) {
                return {};
            }
            current = &assets_[parent->second];
            if (current->type != AssetType::kVehicle) {
                return {};
            }
            if (!current->newId) {
                return KnownLine(current->handlingName);
            }
        }
        return {};
    }

    void PlanNew() {
        for (Asset& asset : assets_) {
            if (!IsVehicle(asset, true)) {
                continue;
            }
            const std::string line = BaseLine(asset);
            if (line.empty()) {
                Reject(asset, !asset.handlingName.empty()
                                  ? "handling.legacyName " + asset.handlingName +
                                        " is no handling.cfg line the content's vehicles name"
                              : asset.parentId >= 0
                                  ? std::string("its basedOn vehicle names no handling.cfg line "
                                                "the content's vehicles name; give "
                                                "handling.legacyName")
                                  : std::string("a new vehicle needs handling.legacyName or a "
                                                "basedOn vehicle to name its handling line"));
                continue;
            }
            const size_t start = asset.ideTail.find(' ') + 1;
            const size_t end = asset.ideTail.find(' ', start);
            asset.ideTail.replace(start, end - start, line);
            asset.handlingName = line;
            const Line& values = lines_[line];
            if (HasBikeRecord(asset, values) && Differs(asset.handling, values.values)) {
                asset.handlingUse = HandlingUse::kOwn;
            }
        }
    }

    // The added handling IDs go to vehicles with vanilla IDs first, then to
    // new vehicles, in asset order.
    void LimitOwnRecords() {
        size_t used = 0;
        for (const bool isNew : {false, true}) {
            for (Asset& asset : assets_) {
                if (!IsVehicle(asset, isNew) || asset.handlingUse != HandlingUse::kOwn) {
                    continue;
                }
                if (used == kAddedHandlingIds) {
                    Reject(asset, "its handling needs records of its own, and all " +
                                      std::to_string(kAddedHandlingIds) +
                                      " handling IDs past handling.cfg are taken");
                    continue;
                }
                ++used;
            }
        }
    }

    std::vector<Asset>& assets_;
    std::vector<std::string>& notes_;
    std::map<int32_t, size_t> byId_;
    std::map<std::string, Line> lines_;
};

}  // namespace

bool ReadHandlingDigests(const core::JsonValue& handling, HandlingDigests& digests,
                         std::string& error) {
    digests = {};
    return ReadGroup<game::HandlingRecord>(handling, HandlingGroup::kCar,
                                           limits::ReadCarHandling, digests, error) &&
           ReadGroup<game::BikeHandlingRecord>(handling, HandlingGroup::kBike,
                                               limits::ReadBikeHandling, digests, error) &&
           ReadGroup<game::FlyingHandlingRecord>(handling, HandlingGroup::kFlying,
                                                 limits::ReadFlyingHandling, digests, error) &&
           ReadGroup<game::BoatHandlingRecord>(handling, HandlingGroup::kBoat,
                                               limits::ReadBoatHandling, digests, error);
}

void PlanHandling(std::vector<Asset>& assets, std::vector<std::string>& notes) {
    Planner(assets, notes).Run();
}

}  // namespace registry
