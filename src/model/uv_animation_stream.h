#pragma once

#include <cstdint>
#include <vector>

namespace core {
class JsonValue;
}

namespace model {

// The native RtAnimAnimation payload; empty for a name-only placeholder.
// Kept independent of the game so its byte layout is unit-testable.
std::vector<uint8_t> UvAnimationStream(const core::JsonValue& animation);

}
