#include "data_tests.h"

#include "converter/convert/level_file.h"
#include "test_support.h"
#include "vfs/streaming_order.h"

#include <string>
#include <vector>

namespace tests {

void RunDataTests() {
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
