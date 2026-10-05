#pragma once

#include "core/json.h"

#include <cstdint>
#include <string>

// The sampling of textureSettings (gtasa-extras.schema.json): the filter and
// wrap values of images no material samples and of texture folders.
namespace texture {

// A filter or wrap value as text: its name, or a number as its decimal
// digits; fallback when the value is absent or of another type.
std::string SettingText(const core::JsonValue* value, const std::string& fallback);

// The RenderWare filter and addressing word of the three values: "nearest"
// and "linear" take the mip mode the raster allows, the other names and the
// numbers are the RenderWare modes as stored (format.md 13.3).
uint32_t SettingsFilterAddressing(const std::string& filter, const std::string& wrapU,
                                  const std::string& wrapV, bool mipmaps);

// The settings an asset's data gives an image of its glb (format.md 13.3):
// the member of its "textures" object named like the image, compared without
// regard to case; nullptr without one.
const core::JsonValue* ImageSettings(const core::JsonValue& data, const std::string& name);

}  // namespace texture
