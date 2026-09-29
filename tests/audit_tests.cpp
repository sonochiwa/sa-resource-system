#include "audit_tests.h"

#include "autotest/legacy_files.h"
#include "test_support.h"

#include <string>

namespace tests {
namespace {

void CheckLegacy(const char* path, bool expected) {
    Check(autotest::IsLegacyFile(path) == expected,
          std::string(path) + (expected ? " is a legacy file" : " is kept"));
}

}  // namespace

void RunAuditTests() {
    Check(autotest::GamePathKey(".\\MODELS\\.\\GTA3.IMG") == "models/gta3.img",
          "path keys fold case, separators and ./ segments");
    for (const char* path :
         {"MODELS\\GTA3.IMG", "models/gta_int.img", "models\\cutscene.img", "models\\player.img",
          "ANIM\\CUTS.IMG", "anim\\anim.img", "ANIM\\PED.IFP", "DATA\\PATHS\\CARREC.IMG",
          "data\\script\\script.img", "MODELS\\HUD.TXD", "models\\effectsPC.txd",
          "models\\txd\\LD_BEAT.txd", "MODELS\\GENERIC\\VEHICLE.TXD", "models\\generic\\wheels.DFF",
          "models\\grass\\grass0_1.dff", "models\\grass\\plant1.txd", "models\\coll\\peds.col",
          "MODELS\\COLL\\WEAPONS.COL", "DATA\\MAPS\\LA\\LAe.IDE", "data\\maps\\LA\\LAe.ipl",
          "data\\maps\\cull.ipl", "DATA\\DEFAULT.IDE", "data\\peds.ide", "data\\txdcut.ide",
          "DATA\\CARMODS.DAT"}) {
        CheckLegacy(path, true);
    }
    for (const char* path :
         {"gta_sa.exe", "data\\gta.dat", "DATA\\DEFAULT.DAT", "data\\handling.cfg",
          "data\\carcols.dat", "data\\info.zon", "data\\script\\main.scm",
          "data\\paths\\tracks.dat", "models\\effects.fxp", "anim\\ped.ifp.bak\\x",
          "audio\\SFX\\GENRL", "text\\american.gxt", "movies\\Logo.mpg", "models\\gta3.img\\x",
          "content\\base\\maps\\LA\\LAe.ipl", "cache\\gta.dat", "data\\maps\\readme.txt",
          "models\\generic\\player.bmp",
          "scripts\\ResourceSystem.asi"}) {
        CheckLegacy(path, false);
    }
}

}  // namespace tests
