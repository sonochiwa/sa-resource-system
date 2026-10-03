#include "registry/upgrade_tables.h"

#include <algorithm>
#include <climits>
#include <iterator>
#include <map>
#include <set>

namespace registry {
namespace {

struct SlotInfo {
    const char* name;
    uint8_t carMod;
    bool replacesPart;
};

// CAtomicModelInfo::SetupVehicleUpgradeFlags: the ug_* mount a part sits on
// (eVehicleUpgradePosn), or the component ID of the vehicle part a
// replacement stands for.
constexpr SlotInfo kSlots[] = {
    {"bonnet", 0, false},      {"bonnetLeft", 1, false},   {"bonnetRight", 2, false},
    {"spoiler", 6, false},     {"wingLeft", 8, false},     {"wingRight", 9, false},
    {"frontBullbar", 10, false}, {"backBullbar", 11, false}, {"lights", 12, false},
    {"roof", 14, false},       {"nitro", 15, false},       {"hydraulics", 16, false},
    {"stereo", 17, false},     {"chassis", 1, true},       {"wheel", 2, true},
    {"exhaust", 19, true},     {"frontBumper", 12, true},  {"rearBumper", 13, true},
    {"miscA", 20, true},       {"miscB", 21, true},        {"miscC", 22, true},
};

// CVehicleModelInfo::LoadVehicleUpgrades adds these two to every vehicle
// with a mods line, after its own parts.
constexpr uint8_t kHydraulicsMod = 16;
constexpr uint8_t kStereoMod = 17;
constexpr size_t kUniversalSlots = 2;

struct GarageInfo {
    const char* name;
    const char* shop;
};

constexpr GarageInfo kGarages[] = {
    {"transfender", "carmod1"},
    {"locoLowCo", "carmod2"},
    {"wheelArchAngels", "carmod3"},
};
static_assert(std::size(kGarages) == static_cast<size_t>(Garage::kCount));

std::string Describe(const Asset& asset) {
    return asset.path + " (" + asset.layerName + ")";
}

bool IsPart(const Asset* asset) {
    return asset && asset->type == AssetType::kUpgrade && !asset->ids.empty();
}

bool IsVehicle(const Asset* asset) {
    return asset && asset->type == AssetType::kVehicle && !asset->ids.empty();
}

// Hydraulics and stereo parts (kUniversalSlots kinds), which every vehicle
// that takes a part is offered.
bool IsUniversal(const UpgradePartFlags& flags) {
    return !flags.replacesPart && (flags.carMod == kHydraulicsMod || flags.carMod == kStereoMod);
}

class Builder {
public:
    Builder(const std::vector<Asset>& assets, const AssetFinder& find, UpgradeTables& tables,
            std::vector<std::string>& notes)
        : assets_(assets), find_(find), tables_(tables), notes_(notes) {}

    void Build() {
        CollectParts();
        BuildVehicleLists();
        BuildWheelSets();
        BuildLinks();
        BuildShop();
    }

private:
    void CollectParts() {
        for (const Asset& asset : assets_) {
            UpgradePartFlags flags;
            if (!IsPart(&asset) ||
                !UpgradeSlotMod(asset.upgrade.slot, flags.carMod, flags.replacesPart)) {
                continue;
            }
            flags.id = asset.Id();
            tables_.parts.push_back(flags);
            parts_.push_back(&asset);
            if (IsUniversal(flags)) {
                (flags.carMod == kHydraulicsMod ? hydraulics_ : stereo_).push_back(&asset);
            }
        }
        for (const Asset* part : parts_) {
            for (const std::string& path : part->upgrade.vehicles) {
                const Asset* vehicle = find_(path);
                if (!IsVehicle(vehicle)) {
                    notes_.push_back("warning: " + Describe(*part) + ": vehicles names " + path +
                                     ", which is no vehicle asset; ignored");
                    continue;
                }
                fittedBy_[vehicle->Id()].push_back(part);
            }
        }
    }

    bool IsUniversalPart(const Asset* part) const {
        return std::find(hydraulics_.begin(), hydraulics_.end(), part) != hydraulics_.end() ||
               std::find(stereo_.begin(), stereo_.end(), part) != stereo_.end();
    }

    // The vehicle's own list first, in its order and with an entry named
    // twice kept twice, as LoadVehicleUpgrades stores every carmods.dat
    // entry; then the parts that name the vehicle and are not in its list,
    // in asset order.
    void BuildVehicleLists() {
        for (const Asset& vehicle : assets_) {
            if (!IsVehicle(&vehicle)) {
                continue;
            }
            std::vector<const Asset*> list;
            bool takesParts = false;
            const auto add = [&](const Asset* part, const Asset& source, bool repeat) {
                takesParts = true;
                if (IsUniversalPart(part) ||
                    (!repeat && std::find(list.begin(), list.end(), part) != list.end())) {
                    return;
                }
                if (list.size() == kMaxVehicleUpgrades) {
                    notes_.push_back("error: " + Describe(source) + ": " + vehicle.path +
                                     " already takes " + std::to_string(kMaxVehicleUpgrades) +
                                     " upgrade parts besides hydraulics and stereo; " +
                                     part->path + " is left out");
                    return;
                }
                list.push_back(part);
            };
            for (const std::string& path : vehicle.upgrades) {
                const Asset* part = find_(path);
                if (!IsPart(part)) {
                    notes_.push_back("warning: " + Describe(vehicle) + ": upgrades names " +
                                     path + ", which is no upgrade asset; ignored");
                    continue;
                }
                add(part, vehicle, true);
            }
            const auto fitted = fittedBy_.find(vehicle.Id());
            if (fitted != fittedBy_.end()) {
                for (const Asset* part : fitted->second) {
                    add(part, *part, false);
                }
            }
            if (!takesParts) {
                continue;
            }
            VehicleUpgradeList entry;
            entry.vehicleId = vehicle.Id();
            for (const Asset* part : list) {
                entry.parts.push_back(part->Id());
            }
            AddUniversal(vehicle, entry);
            tables_.vehicles.push_back(std::move(entry));
        }
    }

    void AddUniversal(const Asset& vehicle, VehicleUpgradeList& entry) {
        const size_t limit = kMaxVehicleUpgrades + kUniversalSlots;
        for (const std::vector<const Asset*>* kind : {&hydraulics_, &stereo_}) {
            for (const Asset* part : *kind) {
                if (entry.parts.size() == limit) {
                    notes_.push_back("error: " + Describe(*part) + ": " + vehicle.path +
                                     " holds " + std::to_string(limit) + " parts with "
                                     "hydraulics and stereo; this one is left out");
                    continue;
                }
                entry.parts.push_back(part->Id());
            }
        }
    }

    // Wheels with a position first, by position, then the others in asset
    // order.
    void BuildWheelSets() {
        for (size_t set = 0; set < kWheelSetCount; ++set) {
            struct Entry {
                int position;
                size_t order;
                const Asset* part;
            };
            std::vector<Entry> entries;
            for (size_t i = 0; i < parts_.size(); ++i) {
                for (const auto& [wheelSet, position] : parts_[i]->upgrade.wheelSets) {
                    if (static_cast<size_t>(wheelSet) == set) {
                        entries.push_back({position < 0 ? INT_MAX : position, i, parts_[i]});
                    }
                }
            }
            std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
                return a.position < b.position;
            });
            for (const Entry& entry : entries) {
                if (tables_.wheelSets[set].size() == kMaxWheelSetSize) {
                    notes_.push_back("error: " + Describe(*entry.part) + ": wheel set " +
                                     std::to_string(set) + " already holds " +
                                     std::to_string(kMaxWheelSetSize) +
                                     " wheels; this one is left out");
                    continue;
                }
                tables_.wheelSets[set].push_back(entry.part->Id());
            }
        }
    }

    void BuildLinks() {
        std::set<std::pair<int32_t, int32_t>> pairs;
        std::map<int32_t, int32_t> partner;
        for (const Asset* part : parts_) {
            if (part->upgrade.linked.empty()) {
                continue;
            }
            const Asset* other = find_(part->upgrade.linked);
            if (!IsPart(other) || other == part) {
                notes_.push_back("warning: " + Describe(*part) + ": linkedUpgrade " +
                                 part->upgrade.linked + " is no other upgrade asset; ignored");
                continue;
            }
            const auto key = std::minmax(part->Id(), other->Id());
            if (!pairs.insert(key).second) {
                continue;
            }
            for (const int32_t id : {part->Id(), other->Id()}) {
                if (partner.count(id) != 0) {
                    notes_.push_back("warning: " + Describe(*part) + ": " +
                                     std::to_string(id) + " is linked to two parts; the "
                                     "game fits only the first pair's partner");
                }
            }
            if (tables_.links.size() == kMaxUpgradeLinks) {
                notes_.push_back("error: " + Describe(*part) + ": " +
                                 std::to_string(kMaxUpgradeLinks) +
                                 " linked pairs are already used; this link is left out");
                continue;
            }
            partner.emplace(part->Id(), other->Id());
            partner.emplace(other->Id(), part->Id());
            tables_.links.emplace_back(part->Id(), other->Id());
        }
    }

    void BuildShop() {
        for (const Asset* part : parts_) {
            if (!part->upgrade.sold) {
                continue;
            }
            UpgradeShopItem item;
            item.id = part->Id();
            item.price = part->upgrade.price;
            item.nameTag = part->upgrade.nameTag;
            item.name = part->upgrade.name.empty() ? part->modelName : part->upgrade.name;
            for (const std::string& garage : part->upgrade.garages) {
                for (size_t i = 0; i < std::size(kGarages); ++i) {
                    if (garage == kGarages[i].name) {
                        item.garages |= static_cast<uint8_t>(1u << i);
                    }
                }
            }
            tables_.shop.push_back(std::move(item));
        }
    }

    const std::vector<Asset>& assets_;
    const AssetFinder& find_;
    UpgradeTables& tables_;
    std::vector<std::string>& notes_;
    std::vector<const Asset*> parts_;
    std::vector<const Asset*> hydraulics_;
    std::vector<const Asset*> stereo_;
    std::map<int32_t, std::vector<const Asset*>> fittedBy_;
};

}  // namespace

const char* GarageName(Garage garage) {
    const size_t index = static_cast<size_t>(garage);
    return index < std::size(kGarages) ? kGarages[index].name : "";
}

const char* GarageShop(Garage garage) {
    const size_t index = static_cast<size_t>(garage);
    return index < std::size(kGarages) ? kGarages[index].shop : "";
}

bool UpgradeSlotMod(std::string_view slot, uint8_t& carMod, bool& replacesPart) {
    for (const SlotInfo& info : kSlots) {
        if (slot == info.name) {
            carMod = info.carMod;
            replacesPart = info.replacesPart;
            return true;
        }
    }
    return false;
}

void BuildUpgradeTables(const std::vector<Asset>& assets, const AssetFinder& find,
                        UpgradeTables& tables, std::vector<std::string>& notes) {
    tables = {};
    Builder(assets, find, tables, notes).Build();
}

}  // namespace registry
