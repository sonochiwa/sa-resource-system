#pragma once

#include "converter/convert/game_files.h"

#include <string>
#include <vector>

namespace convert {

// The handling.cfg lines of one handling ID as text columns, the ID removed:
// the car line (columns B-aj, E absent as in the shipped file) and the
// optional boat (%), bike (!) and flying ($) lines.
struct HandlingDefinition {
    std::string id;
    std::vector<std::string> car;
    std::vector<std::string> boat;
    std::vector<std::string> bike;
    std::vector<std::string> flying;
};

// Column counts after the ID.
constexpr size_t kHandlingCarColumns = 35;
constexpr size_t kHandlingBoatColumns = 14;
constexpr size_t kHandlingBikeColumns = 15;
constexpr size_t kHandlingFlyingColumns = 21;

bool LoadHandlingDefinition(const GameFiles& files, const std::string& handlingId,
                            HandlingDefinition& definition, std::string& error);

}
