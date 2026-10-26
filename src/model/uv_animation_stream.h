#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace core {
class JsonValue;
}

namespace model {

// Empty for a supported stream or name-only placeholder; shared by validate and the loader.
std::string UvAnimationError(const core::JsonValue& animation);

// The native RtAnimAnimation payload; empty for a name-only placeholder.
// Kept independent of the game so its byte layout is unit-testable.
std::vector<uint8_t> UvAnimationStream(const core::JsonValue& animation);

}
