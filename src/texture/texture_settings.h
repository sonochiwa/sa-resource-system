#pragma once

#include "core/json.h"

#include <cstdint>
#include <string>
#include <vector>

// The sampling of textureSettings (asset.schema.json): the filter and wrap
// values of loose PNG files and texture folders.
namespace texture {

// A filter or wrap value as text: its name, or a number as its decimal
// digits; fallback when the value is absent or of another type.
std::string SettingText(const core::JsonValue* value, const std::string& fallback);

// The RenderWare filter and addressing word of the three values: "nearest"
// and "linear" take the mip mode the raster allows, the other names and the
// numbers are the RenderWare modes as stored (format.md 13.3).
uint32_t SettingsFilterAddressing(const std::string& filter, const std::string& wrapU,
                                  const std::string& wrapV, bool mipmaps);

// The loose PNG files of an asset folder in the order the dictionary gets them
// (format.md 13.3): the ones `listed` (the members of the manifest's
// "textures" object) names, in its order, then the others by file name.
// Names compare without regard to case.
std::vector<std::wstring> LoosePngOrder(std::vector<std::wstring> files,
                                        const std::vector<std::string>& listed);

}  // namespace texture
