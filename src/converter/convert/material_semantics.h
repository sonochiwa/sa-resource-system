#pragma once

#include <cstdint>
#include <string>

// Vehicle material conventions the engine keys to colours and texture names
// (CVehicleModelInfo::SetEditableMaterialsCB, CCustomCarPlateMgr), and the
// extras.gtasa values that replace them.
namespace convert {

constexpr const char* kLightsTexture = "vehiclelights128";
// The texture the engine draws on a lamp lens while the lamp is on.
constexpr const char* kLightsOnTexture = "vehiclelightson128";
constexpr const char* kPlateTexture = "carplate";
constexpr const char* kPlateBackTexture = "carpback";
constexpr const char* kDirtTexture = "vehiclegrunge256";
// CVehicleModelInfo::FindTextureCB (0x4C7510) marks a texture whose name
// starts with remap as the paintjob slot (strncmp at 0x4C7542).
constexpr const char* kRemapPrefix = "remap";

// Paint slot of an exact RGB match, or nullptr.
const char* PaintSlotForColour(uint8_t r, uint8_t g, uint8_t b);
// Lamp of an exact RGB match; counts only with the lights texture.
const char* LightForColour(uint8_t r, uint8_t g, uint8_t b);
// The magic RGB of a paint slot or lamp; false for unknown values.
bool ColourForPaintSlot(const std::string& slot, uint8_t rgb[3]);
bool ColourForLight(const std::string& light, uint8_t rgb[3]);

// Environment map mode the engine derives from the texture name.
const char* EnvMapModeForTexture(const std::string& texture);

bool SameTextureName(const std::string& a, const char* b);
bool IsRemapTexture(const std::string& texture);

}
