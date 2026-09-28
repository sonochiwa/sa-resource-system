#include "ui_tests.h"

#include "test_support.h"
#include "ui/texture_sets.h"

#include <string>

namespace tests {

void RunTextureSetTests() {
    for (const char* path : {"ui/hud", "ui/radar/radar00", "ui/script/ld_beat", "textures/particle",
                             "textures/shared/vehicle", "Textures/Shared/Vehicle"}) {
        Check(ui::IsTextureSetLocation(path), std::string(path) + " may hold a texture set");
    }
    for (const char* path : {"ui", "textures", "textures/shared/711c",
                             "textures/shared/vehicle/sub", "ui/a/b/c", "vehicles/infernus"}) {
        Check(!ui::IsTextureSetLocation(path), std::string(path) + " holds no texture set");
    }
}

}  // namespace tests
