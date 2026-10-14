#include "converter/convert/vehicle_definition.h"

#include "converter/ascii_text.h"
#include "converter/convert/carmods_file.h"
#include "converter/convert/data_sections.h"
#include "converter/convert/vehicle_wheel_reference.h"

#include <cstdlib>

namespace convert {

namespace {

constexpr const char* kVehiclesIde = "data/vehicles.ide";
constexpr const char* kCarColsDat = "data/carcols.dat";
constexpr const char* kCarModsDat = "data/carmods.dat";
// Columns 1-11 are required for every vehicle type (CFileLoader::LoadVehicleObject).
constexpr size_t kRequiredIdeColumns = 11;
constexpr size_t kWheelScaleRearColumn = 13;
constexpr size_t kUpgradeClassColumn = 14;

int ToInt(const std::string& text) {
    return static_cast<int>(std::strtol(text.c_str(), nullptr, 10));
}

void ReadIdeColumns(const std::vector<std::string>& fields, VehicleDefinition& definition) {
    definition.id = ToInt(fields[0]);
    definition.model = fields[1];
    definition.txd = fields[2];
    definition.ideType = ToLowerAscii(fields[3]);
    definition.handlingId = fields[4];
    definition.gameName = fields[5];
    definition.anims = fields[6];
    definition.vehicleClass = ToLowerAscii(fields[7]);
    definition.frequency = ToInt(fields[8]);
    definition.flags = static_cast<uint32_t>(std::strtoul(fields[9].c_str(), nullptr, 10));
    definition.compRules = static_cast<uint32_t>(std::strtoul(fields[10].c_str(), nullptr, 16));
    if (fields.size() > kWheelScaleRearColumn) {
        definition.hasWheelColumns = true;
        definition.wheelModel = ToInt(fields[11]);
        definition.wheelScaleFront = std::strtod(fields[12].c_str(), nullptr);
        definition.wheelScaleRear = std::strtod(fields[13].c_str(), nullptr);
    }
    if (fields.size() > kUpgradeClassColumn) {
        definition.hasUpgradeClass = true;
        definition.upgradeClass = ToInt(fields[14]);
    }
}

// CVehicleModelInfo::LoadVehicleColours (0x5B6890) reads carcols.dat from
// top to bottom: a car line gives the model pairs, a car4 line quadruples,
// and every line naming the model replaces what an earlier one set,
// whichever section it is in.
bool ReadColors(const GameFiles& files, VehicleDefinition& definition, std::string& error) {
    std::vector<std::string> lines;
    if (!files.ReadLooseLines(kCarColsDat, lines, error)) {
        return false;
    }
    const std::string model = ToLowerAscii(definition.model);
    ForEachDataLine(lines, [&](const std::string& section, const std::vector<std::string>& fields) {
        const size_t width = section == "car" ? 2 : (section == "car4" ? 4 : 0);
        if (width == 0 || ToLowerAscii(fields[0]) != model) {
            return true;
        }
        definition.colors.clear();
        for (size_t i = 1; i + width <= fields.size(); i += width) {
            std::vector<int> combination;
            for (size_t c = 0; c < width; ++c) {
                combination.push_back(ToInt(fields[i + c]));
            }
            definition.colors.push_back(combination);
        }
        return true;
    });
    return true;
}

bool ReadUpgrades(const GameFiles& files, VehicleDefinition& definition, std::string& error) {
    std::vector<std::string> lines;
    if (!files.ReadLooseLines(kCarModsDat, lines, error)) {
        return false;
    }
    const auto lists = VehicleUpgradeLists(ReadCarModsLines(lines));
    const auto found = lists.find(ToLowerAscii(definition.model));
    if (found != lists.end()) {
        definition.upgrades = found->second;
    }
    return true;
}

}

bool LoadVehicleDefinition(const GameFiles& files, const std::string& model,
                           VehicleDefinition& definition, std::string& error) {
    std::vector<std::string> lines;
    if (!files.ReadLooseLines(kVehiclesIde, lines, error)) {
        return false;
    }
    bool found = false;
    const std::string wanted = ToLowerAscii(model);
    ForEachSectionLine(lines, "cars", [&](const std::vector<std::string>& fields) {
        if (fields.size() < kRequiredIdeColumns || ToLowerAscii(fields[1]) != wanted) {
            return true;
        }
        ReadIdeColumns(fields, definition);
        found = true;
        return false;
    });
    if (!found) {
        error = std::string(kVehiclesIde) + " has no cars line for " + model;
        return false;
    }
    if (!ReadColors(files, definition, error) || !ReadUpgrades(files, definition, error)) {
        return false;
    }
    definition.wheelAsset.clear();
    if (definition.hasWheelColumns && definition.wheelModel != -1 &&
        definition.ideType != "bike" && definition.ideType != "bmx") {
        ModelCatalog catalog;
        return catalog.Load(files.Directory(), error) &&
               VehicleWheelAsset(catalog.ById(definition.wheelModel), definition.wheelModel,
                                 definition.wheelAsset, error);
    }
    return true;
}

bool ListVehicleModels(const GameFiles& files, std::vector<std::string>& models,
                       std::string& error) {
    std::vector<std::string> lines;
    if (!files.ReadLooseLines(kVehiclesIde, lines, error)) {
        return false;
    }
    ForEachSectionLine(lines, "cars", [&](const std::vector<std::string>& fields) {
        if (fields.size() >= kRequiredIdeColumns) {
            models.push_back(ToLowerAscii(fields[1]));
        }
        return true;
    });
    return true;
}

}
