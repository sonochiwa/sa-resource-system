#pragma once

#include <string>

// Debug render test: a glb world object built with the plugin's model and
// texture code outside the registry (the object loader lives elsewhere), set
// up with the game's building pipelines as the game does for map objects,
// and drawn in the world pass at a position the test chooses.
namespace autotest {

// Loads the glb and its texture dictionary; false with the reason logged.
bool LoadTestObject(const std::wstring& glbPath);

// Places the object's origin; the object is drawn from then on.
void PlaceTestObject(float x, float y, float z);

// Draws the object when placed; called at the end of the world pass. Blends
// the day and night vertex colours first, as CEntity::PreRender does.
void RenderTestObject();

}  // namespace autotest
