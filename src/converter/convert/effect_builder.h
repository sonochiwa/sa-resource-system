#pragma once

#include "converter/formats/effect2d.h"
#include "converter/gltf/gltf_document.h"
#include "converter/json_writer.h"

#include <cstddef>
#include <string>
#include <vector>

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

// Adds a geometry's 2dfx light entries as KHR_lights_punctual nodes with
// corona extras below the model root. The engine reads vehicle effects in
// vehicle space, so positions are written relative to the root unchanged.
// Other effect types are listed in notes.
void BuildEffects(gltf::Document& document, const std::vector<formats::Effect2d>& effects,
                  int rootNode, const std::string& where, std::vector<std::string>& notes);

}
