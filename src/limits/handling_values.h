#pragma once

#include "core/json.h"
#include "game/handling_types.h"

#include <string>

// The handling object of a vehicle's asset.json (format.md 7.7, appendix A) read into
// the records handling.cfg lines load into: every column as the game's line
// parser stores it, before cHandlingDataMgr converts car and bike records to
// game units. engineAcceleration is scaled by 0.4 as the line parser scales it.
namespace limits {

enum class HandlingValues {
    // The manifest carries none of the part's columns.
    kAbsent,
    kComplete,
    // Some columns are present, others missing or invalid; `error` says which.
    kIncomplete,
};

// The car line: handling itself, columns B-aj.
HandlingValues ReadCarHandling(const core::JsonValue& handling, game::HandlingRecord& record,
                               std::string& error);

// The '!', '$' and '%' lines: handling.bike, handling.flying, handling.boat.
HandlingValues ReadBikeHandling(const core::JsonValue& handling,
                                game::BikeHandlingRecord& record, std::string& error);
HandlingValues ReadFlyingHandling(const core::JsonValue& handling,
                                  game::FlyingHandlingRecord& record, std::string& error);
HandlingValues ReadBoatHandling(const core::JsonValue& handling,
                                game::BoatHandlingRecord& record, std::string& error);

}  // namespace limits
