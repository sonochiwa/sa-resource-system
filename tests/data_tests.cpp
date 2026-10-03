#include "data_tests.h"

#include "converter/convert/level_file.h"
#include "converter/convert/object_catalog.h"
#include "test_support.h"
#include "vfs/streaming_order.h"

#include <string>
#include <vector>

namespace tests {
namespace {

// The game makes a model an upgrade part only through carmods.dat (link,
// mods and wheel lines, hydralics and stereo after each mods line) and only
// when its name has a part prefix; a veh_mods.ide model carmods.dat never
// names (vanilla bnt_lr_slv1) keeps its own dictionary first.
void TestUpgradeParts() {
    const std::wstring game = TemporaryDirectory(L"catalog");
    WriteFile(game + L"\\data\\default.dat", "");
    WriteFile(game + L"\\data\\gta.dat", "IDE DATA\\MAPS\\veh_mods\\veh_mods.ide\r\n");
    WriteFile(game + L"\\data\\maps\\veh_mods\\veh_mods.ide",
              "objs\r\n"
              "1009, nto_b_s, vehicle, 100, 0\r\n"
              "1087, hydralics, vehicle, 100, 0\r\n"
              "1086, stereo, vehicle, 100, 0\r\n"
              "1109, bbb_lr_slv1, slamvan, 100, 0\r\n"
              "1111, bnt_lr_slv1, slamvan, 100, 0\r\n"
              "1118, wg_l_lr_slv1, slamvan, 100, 0\r\n"
              "1120, wg_r_lr_slv1, slamvan, 100, 0\r\n"
              "1083, wheel_lr2, vehicle, 100, 0\r\n"
              "1200, chain_lr_slv1, slamvan, 100, 0\r\n"
              "end\r\n"
              "cars\r\n"
              "535, slamvan, slamvan, car, SLAMVAN, SLAMVAN, null, richfamily, 5, 0, 1f10\r\n"
              "end\r\n");
    WriteFile(game + L"\\data\\carmods.dat",
              "link\r\nwg_l_lr_slv1, wg_r_lr_slv1\r\nend\r\n"
              "mods\r\nslamvan, BBB_LR_SLV1, nto_b_s, nto_b_s, chain_lr_slv1\r\nend\r\n"
              "wheel\r\n2, wheel_lr2\r\nend\r\n");
    convert::ModelCatalog catalog;
    std::string error;
    if (!catalog.Load(game, error)) {
        Check(false, "upgrade parts: the catalog loads (" + error + ")");
        return;
    }
    const auto part = [&catalog](const char* name) {
        const convert::ModelDefinition* model = catalog.ByName(name);
        return model != nullptr && model->vehicleUpgrade;
    };
    Check(part("bbb_lr_slv1") && part("nto_b_s") && part("hydralics") && part("stereo") &&
              part("wg_l_lr_slv1") && part("wg_r_lr_slv1") && part("wheel_lr2"),
          "upgrade parts: the models of link, mods and wheel lines, hydralics and stereo");
    Check(!part("bnt_lr_slv1"), "upgrade parts: a model carmods.dat never names is no part");
    Check(!part("chain_lr_slv1"), "upgrade parts: a name without a part prefix is no part");
    Check(catalog.TextureSearch(*catalog.ByName("bnt_lr_slv1")) ==
                  std::vector<std::string>({"slamvan", "vehicle"}) &&
              catalog.TextureSearch(*catalog.ByName("bbb_lr_slv1")) ==
                  std::vector<std::string>({"vehicle", "slamvan"}),
          "upgrade parts: only a part looks in the common vehicle dictionary first");
}

}  // namespace

void RunDataTests() {
    TestUpgradeParts();
    const std::string text =
        "# comment IDE DATA\\X.IDE\r\n"
        "IDE DATA\\DEFAULT.IDE\r\n"
        "IDE DATA\\MAPS\\LA\\LAe.IDE\r\n"
        "COLFILE 0 MODELS\\COLL\\WEAPONS.COL\r\n"
        "IPL DATA\\MAPS\\LA\\LAe.IPL\r\n"
        "IMG DATA\\PATHS\\CARREC.IMG\r\n"
        "IMG MODELS\\CUTSCENE.IMG\r\n"
        "IMG MODELS\\OTHER.IMG\r\n"
        "SPLASH loadsc2\r\n"
        "EXIT\r\n"
        "IDE DATA\\AFTER.IDE\r\n";
    convert::LevelPlan plan;
    std::vector<std::string> notes;
    convert::PlanLevelFile("gta.dat", text, plan, notes);
    const std::string expected =
        "# comment IDE DATA\\X.IDE\r\n"
        "IDE maps/DEFAULT.IDE\r\n"
        "IDE maps/la/LAe.IDE\r\n"
        "COLFILE 0 maps/coll/WEAPONS.COL\r\n"
        "IPL maps/la/LAe.IPL\r\n"
        "IMG MODELS\\OTHER.IMG\r\n"
        "SPLASH loadsc2\r\n"
        "EXIT\r\n"
        "IDE DATA\\AFTER.IDE\r\n";
    Check(plan.text == expected, "level file: IDE, COLFILE and IPL paths become logical paths");
    Check(plan.ides.size() == 2 && plan.ides[1].vanillaPath == "DATA\\MAPS\\LA\\LAe.IDE" &&
              plan.ides[1].logicalPath == "maps/la/LAe.IDE",
          "level file: the object type files to copy");
    Check(plan.collisions.size() == 1 && plan.collisions[0].logicalPath == "maps/coll/WEAPONS.COL",
          "level file: the COLFILE file to copy");
    Check(plan.archives.size() == 2 && plan.archives[1].kind == convert::DataArchive::Cutscenes,
          "level file: the car recording and cutscene archives are unpacked");
    Check(plan.droppedLines == 2 && plan.rewrittenLines == 4, "level file: line counts");
    Check(notes.size() == 1, "level file: an unknown IMG line is kept with a note");

    std::string logical;
    Check(!convert::MapCollisionPath("MODELS\\COLL\\SUB\\X.COL", logical) &&
              !convert::MapCollisionPath("MODELS\\X.COL", logical),
          "level file: only files directly in models\\coll map to maps/coll");

    vfs::StreamingOrder order;
    std::string error;
    Check(vfs::ParseStreamingOrder(
              R"({"formatVersion": 1, "resources": ["collision/a.col", "paths/nodes0.dat"],
                  "textureDictionaries": ["radar00", "infernus1"],
                  "animationBlocks": ["bar"]})",
              order, error) &&
              order.resources.size() == 2 && order.textureDictionaries[1] == "infernus1" &&
              order.animationBlocks.size() == 1,
          "streaming order: the three lists are read");
    Check(vfs::ParseStreamingOrder(R"({"formatVersion": 1, "resources": []})", order, error) &&
              order.textureDictionaries.empty(),
          "streaming order: a file of an older converter has no name lists");
    Check(!vfs::ParseStreamingOrder(R"({"formatVersion": 2})", order, error) &&
              !vfs::ParseStreamingOrder(R"({"formatVersion": 1, "animationBlocks": [1]})",
                                        order, error),
          "streaming order: another version or a list of numbers is rejected");
}

}  // namespace tests
