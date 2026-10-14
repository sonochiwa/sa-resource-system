#include "data_tests.h"

#include "converter/convert/carmods_file.h"
#include "converter/convert/level_file.h"
#include "converter/convert/object_catalog.h"
#include "converter/convert/upgrade_catalog.h"
#include "converter/convert/vehicle_wheel_reference.h"
#include "converter/convert/vehicle_data.h"
#include "converter/ascii_text.h"
#include "core/json.h"
#include "registry/vehicle_ide_line.h"
#include "test_support.h"
#include "vfs/streaming_order.h"

#include <initializer_list>
#include <string>
#include <utility>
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
    std::string path;
    Check(convert::VehicleWheelAsset(catalog.ById(1083), 1083, path, error) &&
              path == "vehicles/upgrades/wheel_lr2",
          "vehicle wheel ID resolves through the loaded upgrade catalog");
    for (const int id : {1009, 1111, 1200, 19000}) {
        Check(!convert::VehicleWheelAsset(catalog.ById(id), id, path, error) && path.empty(),
              "non-wheel, unregistered or missing wheel references fail without a stale path");
    }
    convert::ModelDefinition overridden = *catalog.ById(1083);
    overridden.kind = convert::ObjectKind::Clump;
    Check(!convert::VehicleWheelAsset(&overridden, 1083, path, error),
          "a wheel-named clump is not a convertible wheel upgrade");
    overridden = *catalog.ById(1083);
    overridden.vehicleUpgrade = false;
    Check(!convert::VehicleWheelAsset(&overridden, 1083, path, error),
          "a wheel not registered by carmods.dat is rejected");
    Check(!convert::VehicleWheelAsset(catalog.ById(1083), 1082, path, error),
          "wheel reference must match the requested final model ID");
    Check(catalog.TextureSearch(*catalog.ByName("bnt_lr_slv1")) ==
                  std::vector<std::string>({"slamvan", "vehicle"}) &&
              catalog.TextureSearch(*catalog.ByName("bbb_lr_slv1")) ==
                  std::vector<std::string>({"vehicle", "slamvan"}),
          "upgrade parts: only a part looks in the common vehicle dictionary first");
}

std::vector<std::string> Names(std::initializer_list<const char*> names) {
    return std::vector<std::string>(names.begin(), names.end());
}

void TestVehicleWheelDefinition() {
    const std::wstring game = TemporaryDirectory(L"vehicle_wheel_reference");
    WriteFile(game + L"\\models\\gta3.img", std::string("VER2\0\0\0\0", 8));
    WriteFile(game + L"\\data\\default.dat", "");
    WriteFile(game + L"\\data\\gta.dat", "IDE data/maps/veh_mods/veh_mods.ide\n");
    WriteFile(game + L"\\data\\maps\\veh_mods\\veh_mods.ide",
              "objs\n1073, wheel_old, vehicle, 100, 0\n"
              "1073, Wheel_Own, vehicle, 100, 0\nend\n");
    WriteFile(game + L"\\data\\carcols.dat", "car\nend\n");
    WriteFile(game + L"\\data\\carmods.dat", "wheel\n0 Wheel_Own\nend\n");
    const auto line = [&game](const std::string& type, int wheel) {
        WriteFile(game + L"\\data\\vehicles.ide",
                  "cars\n400, own_car, own_car, " + type +
                      ", OWN, OWN, null, normal, 10, 0, 0, " + std::to_string(wheel) +
                      ", 0.7, 0.8, 0\nend\n");
    };
    convert::GameFiles files;
    std::string error;
    Check(files.Open(game, error), "own wheel-reference IMG fixture opens: " + error);
    convert::VehicleDefinition definition;
    line("car", 1073);
    Check(convert::LoadVehicleDefinition(files, "own_car", definition, error) &&
              definition.wheelAsset == "vehicles/upgrades/Wheel_Own",
          "wheel lookup uses the final IDE owner and keeps its logical name");
    convert::HandlingDefinition handling;
    handling.id = "OWN";
    handling.car.assign(convert::kHandlingCarColumns, "0");
    handling.car[0] = "1000";
    handling.car[1] = "1000";
    handling.car[10] = "5";
    handling.car[14] = "R";
    handling.car[15] = "P";
    std::string json;
    std::vector<std::string> notes;
    core::JsonValue root;
    Check(convert::BuildVehicleData(definition, handling, vehicle::VehicleClass::kAutomobile,
                                    {}, json, notes, error) &&
              core::ParseJson(json.data(), json.size(), root, error) && root.Find("wheels") &&
              root.Find("wheels")->StringOr("model", "") == definition.wheelAsset,
          "resolved wheel reference is written into vehicle JSON");
    std::string tail;
    Check(registry::BuildVehicleTail(root, [](std::string_view path) {
              return path == "vehicles/upgrades/Wheel_Own" ? 1073 : -1;
          }, tail, error), "loader regenerates the IDE from resolved wheel data: " + error);
    const auto columns = SplitFields(tail);
    Check(columns.size() >= 4 && columns[columns.size() - 4] == "1073",
          "resolved wheel path reaches the native wheel ID column");
    line("car", -1);
    Check(convert::LoadVehicleDefinition(files, "own_car", definition, error) &&
              definition.wheelAsset.empty(), "default wheel clears a reused resolved path");
    for (const std::string type : {"bike", "bmx"}) {
        line(type, 35);
        Check(convert::LoadVehicleDefinition(files, "own_car", definition, error) &&
                  definition.wheelAsset.empty() && definition.wheelModel == 35,
              "bike steer-angle column is never treated as a wheel model ID");
    }
    line("car", 19000);
    Check(!convert::LoadVehicleDefinition(files, "own_car", definition, error) &&
              error.find("no loaded IDE model") != std::string::npos,
          "unknown wheel ID fails definition loading with its diagnostic");
}

// CVehicleModelInfo::LoadVehicleUpgrades: section words count only outside a
// section, end closes one, a lone vehicle name is a mods line without parts,
// a second mods line writes over the first from entry 0, and every line ends
// with hydralics and stereo.
void TestCarModsLines() {
    const std::vector<std::string> file = {
        "# carmods\r",
        "mods # the rest of a section line is not read\r",
        "  elegy, spl_a exh_a, wg_l_a, wg_r_a\r",
        "elegy, spl_b\r",
        "plain\r",
        "wheel 1 wheel_x\r",
        "endless\r",
        "Infernus nto_b_s\r",
        "Mods\r",
        "wheel\r",
        "1 wheel_a wheel_b\r",
        "x wheel_c\r",
        "1 wheel_d\r",
        "end",
        "link\x1A\r",
        "wg_l_a wg_r_a\r"};
    const std::vector<convert::CarModsLine> lines = convert::ReadCarModsLines(file);
    Check(lines.size() == 7 && lines[0].section == convert::CarModsSection::kMods &&
              lines[0].number == 3 && lines[2].fields == Names({"plain"}) &&
              lines[3].fields == Names({"wheel", "1", "wheel_x"}) &&
              lines[4].section == convert::CarModsSection::kWheel && lines[4].number == 11 &&
              lines[6].fields == Names({"1", "wheel_d"}),
          "carmods.dat: section words count outside a section only, end closes one, and "
          "Ctrl+Z ends the file");
    const auto lists = convert::VehicleUpgradeLists(lines);
    Check(lists.at("elegy") ==
              Names({"spl_b", "hydralics", "stereo", "wg_r_a", "hydralics", "stereo"}),
          "carmods.dat: a second mods line overwrites the list from entry 0 only");
    Check(lists.at("plain") == Names({"hydralics", "stereo"}) && lists.count("wheel") == 1 &&
              lists.count("infernus") == 0,
          "carmods.dat: a lone vehicle name takes hydralics and stereo; lines outside a "
          "section and the section word Mods are skipped");
    bool exact = false;
    Check(convert::AssetUpgradeList(lists.at("wheel"), exact) == Names({"1", "wheel_x"}) &&
              exact,
          "carmods.dat: one mods line maps to the asset list exactly");
    Check(convert::AssetUpgradeList(lists.at("plain"), exact) ==
                  Names({"hydralics", "stereo"}) &&
              exact,
          "carmods.dat: a vehicle without parts lists hydralics and stereo");
    Check(convert::AssetUpgradeList(lists.at("elegy"), exact) == Names({"spl_b", "wg_r_a"}) &&
              !exact,
          "carmods.dat: hydralics and stereo left inside the list are not kept in place");
    std::vector<std::string> overflow = {"mods", "big"};
    for (int i = 0; i < 17; ++i) {
        overflow.back() += " part" + std::to_string(i);
    }
    overflow.push_back("big2" + std::string(600, ' ') + "late");
    overflow.push_back(std::string("nul\0 part_x", 11));
    const auto overflowLists =
        convert::VehicleUpgradeLists(convert::ReadCarModsLines(overflow));
    Check(overflowLists.at("big").size() == 19 &&
              overflowLists.at("big2") == Names({"hydralics", "stereo"}) &&
              overflowLists.count("late") == 1 &&
              overflowLists.at("nul") == Names({"hydralics", "stereo"}),
          "carmods.dat: 17 parts write 19 entries, a line past 511 characters goes on as the "
          "next, and a NUL ends a line");

    // AddWheelUpgrade appends to the set over every wheel line; a set that is
    // no number is -1.
    const std::wstring game = TemporaryDirectory(L"carmods_wheels");
    WriteFile(game + L"\\data\\carmods.dat",
              "wheel\r\n1 wheel_a wheel_b\r\nx wheel_c\r\n1 wheel_d\r\nend\r\n"
              "link\r\nbnt_a\r\nwg_l_a wg_r_a\r\nend\r\n");
    WriteFile(game + L"\\data\\shopping.dat", "");
    convert::UpgradeCatalog catalog;
    std::string error;
    Check(catalog.Load(game, error), "carmods.dat: the upgrade catalog loads: " + error);
    using Sets = std::vector<std::pair<int, int>>;
    Check(catalog.Info("wheel_d").wheelSets == Sets{{1, 2}} &&
              catalog.Info("wheel_c").wheelSets == Sets{{-1, 0}} &&
              catalog.Info("wg_r_a").linked == "wg_l_a" && catalog.Info("bnt_a").linked.empty(),
          "carmods.dat: wheel positions count over the set's lines, links need two names");
}

}  // namespace

void RunDataTests() {
    TestUpgradeParts();
    TestVehicleWheelDefinition();
    TestCarModsLines();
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
              R"({"resources": ["collision/a.col", "paths/nodes0.dat"],
                  "textureDictionaries": ["radar00", "infernus1"],
                  "animationBlocks": ["bar"]})",
              order, error) &&
              order.resources.size() == 2 && order.textureDictionaries[1] == "infernus1" &&
              order.animationBlocks.size() == 1,
          "streaming order: the three lists are read");
    Check(vfs::ParseStreamingOrder(R"({"resources": []})", order, error) &&
              order.textureDictionaries.empty(),
          "streaming order: a file of an older converter has no name lists");
    Check(!vfs::ParseStreamingOrder(R"([1])", order, error) &&
              !vfs::ParseStreamingOrder(R"({"animationBlocks": [1]})", order, error),
          "streaming order: a document that is no object or a list of numbers is rejected");
}

}  // namespace tests
