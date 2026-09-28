#pragma once

#include "converter/formats/effect2d.h"
#include "converter/json_reader.h"

#include <array>
#include <string>
#include <vector>

struct cgltf_light;

// Canonical text of a 2dfx entry as the engine stores it (C2dEffect): the
// type, the position and every field, integers as integers and floats with
// all their digits. The vanilla side reads the plugin chunk; the glb side
// reads extras.gtasa the way the loader does, so equal text means the loader
// rebuilds the vanilla entry exactly.
namespace verify {

std::string EffectKey(const formats::Effect2d& effect);

// A corona node: its KHR light and its corona extras.
std::string LightNodeKey(const std::array<float, 3>& position, const cgltf_light* light,
                         const JsonValue& corona, std::vector<std::string>& problems);

// An effect node: its effect extras.
std::string EffectNodeKey(const std::array<float, 3>& position, const JsonValue& effect,
                          std::vector<std::string>& problems);

}
