#include "handling_tests.h"

#include "registry/asset_registry.h"
#include "registry/handling_plan.h"
#include "registry/vehicle_ide_line.h"
#include "test_support.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace tests {
namespace {

// A complete car group of handling with the given mass, and a bike group.
std::string CarGroup(int mass) {
    return R"("mass":)" + std::to_string(mass) + R"(,"turnMass":2725.3,"dragMultiplier":1.5,
    "centreOfMass":[0,0,-0.25],"percentSubmerged":70,"tractionMultiplier":0.7,
    "tractionLoss":0.8,"tractionBias":0.5,"transmission":{"gears":5,"maxVelocity":240,
    "engineAcceleration":30,"engineInertia":10,"driveType":"fourWheel","engineType":"petrol"},
    "brakeDeceleration":11,"brakeBias":0.51,"abs":false,"steeringLock":30,
    "suspension":{"forceLevel":1.2,"dampingLevel":0.19,"highSpeedComDamp":0,"upperLimit":0.25,
    "lowerLimit":-0.1,"frontRearBias":0.5,"antiDiveMultiplier":0.4},"seatOffsetDistance":0.37,
    "collisionDamageMultiplier":0.72,"monetaryValue":95000,"frontLights":"small",
    "rearLights":"small","animGroup":1)";
}

const char kBikeGroup[] = R"("bike":{"leanFwdCOM":0.1,"leanFwdForce":0.2,"leanBakCOM":0.15,
    "leanBackForce":0.1,"maxLean":45,"fullAnimLean":38,"desLean":0.9,"speedSteer":0.6,
    "slipSteer":0.5,"noPlayerCOMz":0.1,"wheelieAng":35,"stoppieAng":-40,"wheelieSteer":-0.01,
    "wheelieStabMult":0.5,"stoppieStabMult":0.4})";

// The members of a handling object: a line and a car group of that mass.
std::string Line(const std::string& name, int mass) {
    return R"("legacyName": ")" + name + "\"," + CarGroup(mass);
}

// A vehicle's data: a vanilla ID or none (-1), basedOn or none, and the
// members of its handling object.
std::string VehicleData(const std::string& type, int32_t id, const std::string& basedOn,
                        const std::string& handling) {
    return R"({"vehicleType": ")" + type + "\"," +
           (id >= 0 ? "\"legacyId\": " + std::to_string(id) + "," : std::string()) +
           (basedOn.empty() ? std::string() : "\"basedOn\": \"" + basedOn + "\",") +
           R"("gameName": "CAR", "vehicleClass": "normal", "frequency": 1, "handling": {)" +
           handling + "}}";
}

void WriteVehicle(const std::wstring& layer, const std::string& name, const std::string& data) {
    WriteFile(layer + L"\\vehicles\\" + std::wstring(name.begin(), name.end()) + L".glb",
              AssetGlb(data));
}

// The base content of the handling tests: vanilla vehicles on their lines,
// two of them sharing GLENDALE.
void WriteBaseVehicles(const std::wstring& base) {
    WriteVehicle(base, "infernus", VehicleData("automobile", 411, "", Line("INFERNUS", 1400)));
    WriteVehicle(base, "glendale", VehicleData("automobile", 466, "", Line("GLENDALE", 1600)));
    WriteVehicle(base, "glenshit", VehicleData("automobile", 604, "", Line("GLENDALE", 1600)));
    WriteVehicle(base, "pcj600",
                 VehicleData("bike", 461, "", Line("PCJ600", 500) + "," + kBikeGroup));
    WriteVehicle(base, "admiral", VehicleData("automobile", 445, "", Line("ADMIRAL", 1650)));
    WriteVehicle(base, "premier", VehicleData("automobile", 426, "", Line("PREMIER", 1600)));
    WriteVehicle(base, "sentinel", VehicleData("automobile", 405, "", Line("SENTINEL", 1500)));
}

// A mod that changes lines, adds vehicles over lines and parents, and swaps
// the lines of two vanilla vehicles.
void WriteModVehicles(const std::wstring& mod) {
    WriteVehicle(mod, "infernus", VehicleData("automobile", 411, "", Line("INFERNUS", 1500)));
    WriteVehicle(mod, "glendale", VehicleData("automobile", 466, "", Line("GLENDALE", 1700)));
    WriteVehicle(mod, "same", VehicleData("automobile", -1, "vehicles/glenshit", ""));
    WriteVehicle(mod, "own",
                 VehicleData("automobile", -1, "vehicles/glenshit", CarGroup(2000)));
    WriteVehicle(mod, "chain", VehicleData("automobile", -1, "vehicles/same", ""));
    WriteVehicle(mod, "nobike", VehicleData("bike", -1, "vehicles/infernus", ""));
    WriteVehicle(mod, "bike", VehicleData("bike", -1, "", R"("legacyName": "PCJ600")"));
    WriteVehicle(mod, "badline", VehicleData("automobile", -1, "", R"("legacyName": "FOO")"));
    WriteVehicle(mod, "admiral", VehicleData("automobile", 445, "", Line("ZZLINE", 1650)));
    WriteVehicle(mod, "zzchild", VehicleData("automobile", -1, "vehicles/admiral", ""));
    WriteVehicle(mod, "premier", VehicleData("automobile", 426, "", R"("legacyName": "SENTINEL")"));
    WriteVehicle(mod, "sentinel", VehicleData("automobile", 405, "", R"("legacyName": "PREMIER")"));
}

// The handling plan (format.md 7.7): a changed line that one vehicle uses
// is written over, a shared one gives records of its own, new vehicles
// build over a line and use records of their own only for other values, and
// two-wheelers need a bike record.
void TestHandlingPlan() {
    const std::wstring game = TemporaryDirectory(L"handling");
    WriteBaseVehicles(game + L"\\content");
    WriteModVehicles(game + L"\\mods\\cars");
    std::vector<std::string> notes;
    registry::AssetRegistry assets;
    BuildRegistry(game, assets, notes);
    const auto use = [&assets](const char* path) {
        const registry::Asset* asset = assets.FindByPath(path);
        return asset && !asset->ids.empty() ? static_cast<int>(asset->handlingUse) : -1;
    };
    Check(use("vehicles/infernus") == static_cast<int>(registry::HandlingUse::kWriteLine),
          "a changed line that one vehicle uses is written over");
    Check(use("vehicles/glendale") == static_cast<int>(registry::HandlingUse::kOwn),
          "a changed line that two vehicles use gives records of its own");
    Check(use("vehicles/glenshit") == static_cast<int>(registry::HandlingUse::kLine),
          "an unchanged vehicle keeps its line");
    const registry::Asset* same = assets.FindByPath("vehicles/same");
    Check(same && same->handlingName == "GLENDALE" &&
              use("vehicles/same") == static_cast<int>(registry::HandlingUse::kLine),
          "a new vehicle without handling groups uses its parent's line");
    Check(use("vehicles/own") == static_cast<int>(registry::HandlingUse::kOwn),
          "a new vehicle with other values gets records of its own");
    const registry::Asset* chain = assets.FindByPath("vehicles/chain");
    Check(chain && chain->handlingName == "GLENDALE",
          "the line follows the basedOn chain through new vehicles");
    Check(use("vehicles/nobike") == -1 && HasNote(notes, "reads a bike record"),
          "a two-wheeler over a line without a bike record is absent");
    Check(use("vehicles/bike") == static_cast<int>(registry::HandlingUse::kLine),
          "a two-wheeler over a bike line is accepted");
    Check(use("vehicles/badline") == -1 && HasNote(notes, "FOO is no handling.cfg line"),
          "a legacyName naming no line of the content is rejected");
    Check(use("vehicles/admiral") == -1 && HasNote(notes, "ZZLINE is no handling.cfg line"),
          "a vanilla vehicle moved to a line no base copy names is rejected");
    Check(use("vehicles/zzchild") == -1 &&
              HasNote(notes, "its basedOn vehicle names no handling.cfg line"),
          "a new vehicle over a rejected vehicle's unknown line is rejected");
    const registry::Asset* premier = assets.FindByPath("vehicles/premier");
    const registry::Asset* sentinel = assets.FindByPath("vehicles/sentinel");
    Check(premier && sentinel && !premier->ids.empty() && !sentinel->ids.empty() &&
              premier->handlingName == "SENTINEL" && sentinel->handlingName == "PREMIER",
          "vanilla vehicles may swap lines that base copies name");
}

// 46 vehicles at most get handling records of their own (format.md 7.7).
void TestOwnRecordLimit() {
    const std::wstring game = TemporaryDirectory(L"handling_limit");
    WriteBaseVehicles(game + L"\\content");
    const std::wstring many = game + L"\\mods\\many";
    for (int i = 0; i < 47; ++i) {
        WriteVehicle(many, "many" + std::to_string(i),
                     VehicleData("automobile", -1, "vehicles/glenshit", CarGroup(3000 + i)));
    }
    std::vector<std::string> notes;
    registry::AssetRegistry assets;
    BuildRegistry(game, assets, notes);
    size_t own = 0;
    for (const registry::Asset& asset : assets.Assets()) {
        own += asset.type == registry::AssetType::kVehicle && !asset.ids.empty() &&
                       asset.handlingUse == registry::HandlingUse::kOwn
                   ? 1
                   : 0;
    }
    Check(own == 46 && HasNote(notes, "all 46 handling IDs past handling.cfg are taken"),
          "46 vehicles get records of their own, the next is absent");
}

// Colours as CVehicleModelInfo::LoadVehicleColours takes them from one
// carcols.dat line, and game names the IDE line can carry.
void TestVehicleColumns() {
    const std::wstring game = TemporaryDirectory(L"colours");
    const std::wstring mod = game + L"\\content";
    const auto withColours = [](const std::string& colours) {
        std::string data = VehicleData("automobile", -1, "", R"("legacyName": "X")");
        data.insert(data.find("\"handling\""), "\"colors\": " + colours + ", ");
        return data;
    };
    WriteVehicle(mod, "pairs", withColours("[[1, 2], [3, 4]]"));
    WriteVehicle(mod, "quads", withColours("[[1, 2, 3, 255]]"));
    WriteVehicle(mod, "three", withColours("[[1, 2, 3]]"));
    WriteVehicle(mod, "mixed", withColours("[[1, 2], [1, 2, 3, 4]]"));
    WriteVehicle(mod, "byte", withColours("[[256, 1]]"));
    std::vector<std::string> notes;
    registry::AssetRegistry assets;
    BuildRegistry(game, assets, notes);
    const registry::Asset* pairs = assets.FindByPath("vehicles/pairs");
    Check(pairs && pairs->colors.size() == 2 && assets.FindByPath("vehicles/quads"),
          "pairs and quadruples of byte indices are accepted");
    Check(!assets.FindByPath("vehicles/three") && !assets.FindByPath("vehicles/mixed") &&
              !assets.FindByPath("vehicles/byte") &&
              HasNote(notes, "colors needs combinations of 2 or of 4 palette indices 0-255"),
          "other colours reject the asset");

    std::string column;
    std::string error;
    Check(registry::IdeGameName("MY CAR", column, error) && column == "MY_CAR",
          "a space of the game name is written as _");
    Check(!registry::IdeGameName("A,B", column, error) &&
              !registry::IdeGameName("TOOLONGX", column, error) &&
              !registry::IdeGameName("", column, error),
          "a comma, an empty or an over-long game name is rejected");
}

void TestCyclicHandling() {
    std::vector<registry::Asset> assets(20002);
    for (int i = 0; i < 2; ++i) {
        registry::Asset& asset = assets[20000 + i];
        asset.type = registry::AssetType::kVehicle;
        asset.newId = true;
        asset.ids = {11682 + i};
        asset.parentId = 11683 - i;
        asset.vehicleType = "automobile";
        asset.path = "vehicles/cycle" + std::to_string(i);
        asset.ideTail = "automobile INFERNUS CAR";
    }
    std::vector<std::string> notes;
    registry::PlanHandling(assets, notes);
    Check(assets[20000].ids.empty() && assets[20001].ids.empty() &&
              HasNote(notes, "its basedOn vehicle names no handling.cfg line"),
          "cyclic handling rejects both vehicles in a large registry without stack growth");
}

void TestParentDiagnostics() {
    const std::wstring game = TemporaryDirectory(L"vehicle_parents");
    WriteBaseVehicles(game + L"\\content");
    const std::wstring mod = game + L"\\mods\\parents";
    const std::string line = R"("legacyName":"INFERNUS")";
    WriteVehicle(mod, "missing", VehicleData("automobile", -1, "vehicles/absent", line));
    WriteVehicle(mod, "cyclea", VehicleData("automobile", -1, "vehicles/cycleb", line));
    WriteVehicle(mod, "cycleb", VehicleData("automobile", -1, "vehicles/cyclea", line));
    WriteVehicle(mod, "inherit_a", VehicleData("automobile", -1, "vehicles/inherit_b", ""));
    WriteVehicle(mod, "inherit_b", VehicleData("automobile", -1, "vehicles/inherit_a", ""));
    WriteFile(game + L"\\content\\objects\\notcar.glb",
              AssetGlb(R"({"drawDistance":40,"legacyId":1337})"));
    WriteVehicle(mod, "wrongtype", VehicleData("automobile", -1, "objects/notcar", line));
    registry::AssetRegistry assets;
    std::vector<std::string> notes;
    BuildRegistry(game, assets, notes);
    const registry::Asset* missing = assets.FindByPath("vehicles/missing");
    Check(missing && !missing->ids.empty() && missing->parentId == -1 &&
              HasNote(notes, "basedOn vehicles/absent is not a known asset; ignored"),
          "a missing parent warns while an explicit known handling line remains usable");
    for (const char* name : {"cyclea", "cycleb", "wrongtype"}) {
        const std::string path = std::string("vehicles/") + name;
        const registry::Asset* asset = assets.FindByPath(path);
        Check(asset && !asset->ids.empty() && assets.VanillaVehicleParent(*asset) == -1 &&
                  HasNote(notes, path + " (parents): basedOn chain reaches no vanilla vehicle"),
              "an invalid behaviour chain keeps valid handling and warns: " + path);
    }
    for (const char* name : {"inherit_a", "inherit_b"}) {
        const std::string path = std::string("vehicles/") + name;
        const registry::Asset* asset = assets.FindByPath(path);
        Check((!asset || asset->ids.empty()) &&
                  HasNote(notes, path + " (parents): its basedOn vehicle names no "
                                       "handling.cfg line"),
              "a cycle cannot provide a handling line: " + path);
    }
}

}  // namespace

void RunHandlingTests() {
    std::printf("handling\n");
    TestHandlingPlan();
    TestOwnRecordLimit();
    TestVehicleColumns();
    TestCyclicHandling();
    TestParentDiagnostics();
}

}  // namespace tests
