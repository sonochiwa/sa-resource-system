#include "converter/convert/handling_definition.h"

#include "converter/ascii_text.h"

namespace convert {

namespace {

constexpr const char* kHandlingCfg = "data/handling.cfg";

// Lines starting with these characters are not handling data.
bool IsComment(const std::string& line) {
    return line.empty() || line[0] == ';' || line[0] == '#';
}

bool CheckColumns(const std::vector<std::string>& columns, size_t expected, const char* what,
                  const std::string& id, std::string& error) {
    if (columns.empty() || columns.size() == expected) {
        return true;
    }
    error = std::string(kHandlingCfg) + ": " + what + " line of " + id + " has " +
            std::to_string(columns.size()) + " columns, expected " + std::to_string(expected);
    return false;
}

}

bool LoadHandlingDefinition(const GameFiles& files, const std::string& handlingId,
                            HandlingDefinition& definition, std::string& error) {
    std::vector<std::string> lines;
    if (!files.ReadLooseLines(kHandlingCfg, lines, error)) {
        return false;
    }
    definition.id = handlingId;
    for (const std::string& raw : lines) {
        const std::string line = TrimAscii(raw);
        if (IsComment(line)) {
            continue;
        }
        std::vector<std::string> fields = SplitFields(line);
        std::vector<std::string>* target = &definition.car;
        if (fields[0] == "%" || fields[0] == "!" || fields[0] == "$") {
            target = fields[0] == "%" ? &definition.boat
                     : fields[0] == "!" ? &definition.bike
                                        : &definition.flying;
            fields.erase(fields.begin());
        } else if (fields[0] == "^") {
            continue;
        }
        if (!fields.empty() && fields[0] == handlingId) {
            target->assign(fields.begin() + 1, fields.end());
        }
    }
    if (definition.car.empty()) {
        error = std::string(kHandlingCfg) + " has no line for " + handlingId;
        return false;
    }
    return CheckColumns(definition.car, kHandlingCarColumns, "car", handlingId, error) &&
           CheckColumns(definition.boat, kHandlingBoatColumns, "boat", handlingId, error) &&
           CheckColumns(definition.bike, kHandlingBikeColumns, "bike", handlingId, error) &&
           CheckColumns(definition.flying, kHandlingFlyingColumns, "flying", handlingId, error);
}

}
