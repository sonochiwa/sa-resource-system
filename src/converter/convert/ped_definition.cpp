#include "converter/convert/ped_definition.h"

#include "converter/convert/data_sections.h"

#include <cstdlib>

namespace convert {

namespace {

constexpr const char* kPedsIde = "data/peds.ide";
// LoadPedObject scans fourteen columns.
constexpr size_t kPedColumns = 14;

}

bool LoadPedDefinitions(const GameFiles& files, std::vector<PedDefinition>& peds,
                        std::string& error) {
    std::vector<std::string> lines;
    if (!files.ReadLooseLines(kPedsIde, lines, error)) {
        return false;
    }
    ForEachSectionLine(lines, "peds", [&](const std::vector<std::string>& fields) {
        if (fields.size() < kPedColumns) {
            return true;
        }
        PedDefinition ped;
        ped.id = static_cast<int>(std::strtol(fields[0].c_str(), nullptr, 10));
        ped.model = fields[1];
        ped.txd = fields[2];
        ped.pedType = fields[3];
        ped.statType = fields[4];
        ped.animGroup = fields[5];
        ped.carsMask = static_cast<uint32_t>(std::strtoul(fields[6].c_str(), nullptr, 16));
        ped.flags = static_cast<uint32_t>(std::strtoul(fields[7].c_str(), nullptr, 16));
        ped.animFile = fields[8];
        ped.radio1 = static_cast<int>(std::strtol(fields[9].c_str(), nullptr, 10));
        ped.radio2 = static_cast<int>(std::strtol(fields[10].c_str(), nullptr, 10));
        ped.voiceType = fields[11];
        ped.voiceMin = fields[12];
        ped.voiceMax = fields[13];
        peds.push_back(ped);
        return true;
    });
    if (peds.empty()) {
        error = std::string(kPedsIde) + " has no peds lines";
        return false;
    }
    return true;
}

}
