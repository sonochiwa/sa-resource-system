#pragma once

#include "converter/formats/effect2d.h"
#include "converter/gltf/gltf_document.h"
#include "converter/json_writer.h"

#include <cstddef>

namespace convert {

// An enum value of the 2dfx data as its schema name, or as the stored integer
// when the value has no name.
template <size_t Count>
void WriteEnumValue(JsonWriter& json, const char* key, int value,
                    const char* const (&names)[Count]) {
    if (value >= 0 && static_cast<size_t>(value) < Count) {
        json.StringField(key, names[value]);
    } else {
        json.IntField(key, value);
    }
}

// Adds a 2dfx light entry as a KHR_lights_punctual node with corona extras
// below the model root. The engine reads 2dfx positions in model space, so
// the position is written relative to the root unchanged.
void BuildLightNode(gltf::Document& document, const formats::Vec3& position,
                    const formats::LightEffect& light, int rootNode);

}
