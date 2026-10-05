#include "converter/convert/upgrade_catalog.h"

#include "converter/ascii_text.h"
#include "converter/convert/carmods_file.h"
#include "converter/file_io.h"

#include <cstdlib>
#include <string_view>

namespace convert {

namespace {

constexpr const char* kCarModsDat = "data/carmods.dat";
constexpr const char* kShoppingDat = "data/shopping.dat";

struct PrefixSlot {
    std::string_view prefix;
    const char* slot;
};

// CAtomicModelInfo::SetupVehicleUpgradeFlags tests the mounted parts first,
// then the replacement parts, each by name prefix ("wg_r" has no underscore).
constexpr PrefixSlot kPrefixes[] = {
    {"bnt_", "bonnet"},        {"bntl_", "bonnetLeft"},   {"bntr_", "bonnetRight"},
    {"spl_", "spoiler"},       {"wg_l_", "wingLeft"},     {"wg_r", "wingRight"},
    {"fbb_", "frontBullbar"},  {"bbb_", "backBullbar"},   {"lgt_", "lights"},
    {"rf_", "roof"},           {"nto_", "nitro"},         {"hydralics", "hydraulics"},
    {"stereo", "stereo"},      {"chss_", "chassis"},      {"wheel_", "wheel"},
    {"exh_", "exhaust"},       {"fbmp_", "frontBumper"},  {"rbmp_", "rearBumper"},
    {"misc_a_", "miscA"},      {"misc_b_", "miscB"},      {"misc_c_", "miscC"},
};

// The shopping.dat shops of the mod garages (gtasa-extras.schema.json upgradeGarage).
struct GarageShop {
    const char* shop;
    const char* garage;
};

constexpr GarageShop kGarageShops[] = {
    {"carmod1", "transfender"},
    {"carmod2", "locoLowCo"},
    {"carmod3", "wheelArchAngels"},
};

// A CarMods price line: name, name tag, two stat names and changes, price.
constexpr size_t kPriceField = 6;

}

std::string UpgradeSlotOf(const std::string& lowerName) {
    for (const PrefixSlot& entry : kPrefixes) {
        if (lowerName.compare(0, entry.prefix.size(), entry.prefix) == 0) {
            return entry.slot;
        }
    }
    return {};
}

bool UpgradeCatalog::Load(const std::filesystem::path& gameDir, std::string& error) {
    std::vector<std::string> lines;
    if (!ReadFileLines(gameDir / std::filesystem::u8path(kCarModsDat), lines, error)) {
        return false;
    }
    // AddWheelUpgrade appends a wheel to its set, whichever line names it.
    std::map<int, int> wheelCounts;
    for (const CarModsLine& line : ReadCarModsLines(lines)) {
        const std::vector<std::string>& fields = line.fields;
        if (line.section == CarModsSection::kLink && fields.size() >= 2) {
            links_[ToLowerAscii(fields[0])] = ToLowerAscii(fields[1]);
            links_[ToLowerAscii(fields[1])] = ToLowerAscii(fields[0]);
        } else if (line.section == CarModsSection::kWheel) {
            // sscanf "%d" of the line, which leaves the set -1 without a number.
            char* end = nullptr;
            const long number = std::strtol(fields[0].c_str(), &end, 10);
            const int set = end == fields[0].c_str() ? -1 : static_cast<int>(number);
            for (size_t i = 1; i < fields.size(); ++i) {
                wheelSets_[ToLowerAscii(fields[i])].emplace_back(set, wheelCounts[set]++);
            }
        }
    }
    lines.clear();
    if (!ReadFileLines(gameDir / std::filesystem::u8path(kShoppingDat), lines, error)) {
        return false;
    }
    std::vector<std::string> sections;
    for (const std::string& raw : lines) {
        const std::string line = TrimAscii(std::string_view(raw).substr(0, raw.find('#')));
        const std::vector<std::string> fields = SplitFields(line);
        if (fields.empty()) {
            continue;
        }
        const std::string word = ToLowerAscii(fields[0]);
        if (word == "section" && fields.size() > 1) {
            sections.push_back(ToLowerAscii(fields[1]));
        } else if (word == "end") {
            if (!sections.empty()) {
                sections.pop_back();
            }
        } else if (sections.size() == 2 && sections[0] == "prices" &&
                   sections[1] == "carmods" && fields.size() > kPriceField) {
            prices_[word] = {std::atoi(fields[kPriceField].c_str()), fields[1]};
        } else if (sections.size() == 2 && sections[0] == "shops" && word == "item" &&
                   fields.size() > 1) {
            for (const GarageShop& shop : kGarageShops) {
                if (sections[1] == shop.shop) {
                    garages_[ToLowerAscii(fields[1])].push_back(shop.garage);
                }
            }
        }
    }
    return true;
}

UpgradeInfo UpgradeCatalog::Info(const std::string& lowerName) const {
    UpgradeInfo info;
    info.slot = UpgradeSlotOf(lowerName);
    if (const auto link = links_.find(lowerName); link != links_.end()) {
        info.linked = link->second;
    }
    if (const auto sets = wheelSets_.find(lowerName); sets != wheelSets_.end()) {
        info.wheelSets = sets->second;
    }
    if (const auto price = prices_.find(lowerName); price != prices_.end()) {
        info.priced = true;
        info.price = price->second.first;
        info.nameTag = price->second.second;
    }
    if (const auto garages = garages_.find(lowerName); garages != garages_.end()) {
        info.garages = garages->second;
    }
    return info;
}

}
