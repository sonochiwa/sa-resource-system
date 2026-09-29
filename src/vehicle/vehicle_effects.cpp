#include "vehicle/vehicle_effects.h"

#include "core/json.h"
#include "core/log.h"
#include "model/effect_values.h"

#include <cstring>
#include <string>

namespace vehicle {
namespace {

constexpr uint32_t kTypeLight = 0;

// The light payload of a corona node, empty when the node has no corona.
std::vector<uint8_t> ReadLight(const DataNode& data) {
    core::JsonValue storage;
    std::string error;
    const char* json = data.node->extras.data;
    if (!json || !core::ParseJson(json, std::strlen(json), storage, error)) {
        return {};
    }
    const core::JsonValue* gtasa = storage.Find("gtasa");
    const core::JsonValue* corona = gtasa ? gtasa->Find("corona") : nullptr;
    return corona ? model::LightPayload(*data.node, *corona) : std::vector<uint8_t>();
}

template <typename T>
void Append(std::vector<uint8_t>& out, const T& value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}

}  // namespace

std::vector<uint8_t> BuildEffectStream(const VehicleTree& tree) {
    std::vector<uint8_t> entries;
    uint32_t count = 0;
    for (const DataNode& data : tree.lights) {
        const std::vector<uint8_t> light = ReadLight(data);
        if (light.empty()) {
            core::Log("node %s: corona without its fields, skipped",
                      data.node->name ? data.node->name : "");
            continue;
        }
        const float position[3] = {data.world.m[12], data.world.m[13], data.world.m[14]};
        Append(entries, position);
        Append(entries, kTypeLight);
        Append(entries, static_cast<uint32_t>(light.size()));
        entries.insert(entries.end(), light.begin(), light.end());
        ++count;
    }
    if (count == 0) {
        return {};
    }
    std::vector<uint8_t> stream;
    Append(stream, count);
    stream.insert(stream.end(), entries.begin(), entries.end());
    return stream;
}

}  // namespace vehicle
