#include "converter/convert/vehicle_definition.h"

#include "converter/ascii_text.h"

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

// Walks the non-comment lines of a sectioned data file, handing each line
// of the wanted section to visit. Returns false to stop.
template <typename Visit>
bool ForEachSectionLine(const std::vector<std::string>& lines, const std::string& wanted,
                        Visit visit) {
    std::string section;
    for (const std::string& raw : lines) {
        const std::string line = TrimAscii(std::string_view(raw).substr(0, raw.find('#')));
        if (line.empty()) {
            continue;
        }
        const std::vector<std::string> fields = SplitFields(line);
        if (fields.size() == 1) {
            const std::string word = ToLowerAscii(fields[0]);
            section = word == "end" ? std::string() : word;
            continue;
        }
        if (section == wanted && !visit(fields)) {
            return false;
        }
    }
    return true;
}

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

bool ReadColors(const GameFiles& files, VehicleDefinition& definition, std::string& error) {
    std::vector<std::string> lines;
    if (!files.ReadLooseLines(kCarColsDat, lines, error)) {
        return false;
    }
    const std::string model = ToLowerAscii(definition.model);
    for (const char* section : {"car", "car4"}) {
        const size_t width = std::string(section) == "car" ? 2 : 4;
        ForEachSectionLine(lines, section, [&](const std::vector<std::string>& fields) {
            if (ToLowerAscii(fields[0]) != model) {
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
            return false;
        });
    }
    return true;
}

bool ReadUpgrades(const GameFiles& files, VehicleDefinition& definition, std::string& error) {
    std::vector<std::string> lines;
    if (!files.ReadLooseLines(kCarModsDat, lines, error)) {
        return false;
    }
    const std::string model = ToLowerAscii(definition.model);
    ForEachSectionLine(lines, "mods", [&](const std::vector<std::string>& fields) {
        if (ToLowerAscii(fields[0]) != model) {
            return true;
        }
        definition.upgrades.assign(fields.begin() + 1, fields.end());
        return false;
    });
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
    return ReadColors(files, definition, error) && ReadUpgrades(files, definition, error);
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
