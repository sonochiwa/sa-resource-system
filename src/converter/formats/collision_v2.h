#pragma once

#include "converter/formats/collision.h"

// The offset-addressed body of COL2, COL3 and COL4 entries.
namespace formats {

// entry spans the whole entry, file header included; model already holds
// the version, name and model ID.
ParseStatus ParseColModelV2(ByteSpan entry, ColModel& model);

}
