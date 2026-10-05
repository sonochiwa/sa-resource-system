#pragma once

#include "converter/convert/object_converter.h"

#include <filesystem>

namespace verify {

struct ObjectVerification {
    size_t differences = 0;
    size_t explained = 0;
    size_t problems = 0;
};

// Reads a converted object or weapon back (its glb and the data on its root
// node) and compares it with the vanilla DFF, the COL entry the engine
// binds, the textures of its TXD chain and the IDE line; prints the
// comparison, with the summary lines when detailed is set. glbOverride
// replaces the converted glb (for a file saved by another tool). True when
// the glb loads and nothing differs.
bool VerifyObject(convert::ObjectContext& context, const convert::ModelDefinition& definition,
                  const std::filesystem::path& glbOverride, bool detailed,
                  ObjectVerification& result);

}
