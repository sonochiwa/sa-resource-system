#include "registry_tests.h"

#include "core/json.h"
#include "registry/asset_registry.h"
#include "registry/glb_facts.h"
#include "registry/id_table.h"
#include "registry/ide_lines.h"
#include "registry/upgrade_tables.h"
#include "registry/vehicle_ide_line.h"
#include "test_support.h"
#include "vfs/file_index.h"
#include "vfs/index_cache.h"
#include "vfs/layers.h"

#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tests {
namespace {

// The infernus manifest of the format examples, shortened to the columns
// the IDE line needs.
const char kInfernus[] = R"({
  "formatVersion": 1, "type": "vehicle", "legacyId": 411, "vehicleType": "automobile",
  "gameName": "INFERNU", "animationBlock": null, "vehicleClass": "executive",
  "frequency": 5, "legacyFlags": 0, "extraRules": [],
  "wheels": {"model": null, "scaleFront": 0.7, "scaleRear": 0.7, "upgradeClass": 0},
  "colors": [[12, 1], [64, 1]], "handling": {"legacyName": "INFERNUS"}
})";

const char kNewCar[] = R"({
  "formatVersion": 1, "type": "vehicle", "vehicleType": "automobile", "basedOn":
  "vehicles/infernus", "gameName": "NEWCAR", "vehicleClass": "executive", "frequency": 0,
  "handling": {"legacyName": "INFERNUS"}
})";

const char kVariantsGlb[] =
    R"({"asset":{"version":"2.0"},"extensions":{"KHR_materials_variants":)"
    R"({"variants":[{"name":"a"},{"name":"b"},{"name":"c"}]}}})";

core::JsonValue Parse(const char* text) {
    core::JsonValue value;
    std::string error;
    core::ParseJson(text, std::char_traits<char>::length(text), value, error);
    return value;
}

std::string Tail(const char* manifest, registry::AssetType type) {
    std::string tail;
    std::string error;
    const registry::IdLookup lookup = [](std::string_view) { return 1025; };
    if (!registry::BuildIdeTail(Parse(manifest), type, lookup, tail, error)) {
        return "error: " + error;
    }
    return tail;
}

// The columns CFileLoader::LoadObject (0x5B3C60) takes from an objs line:
// the short form unless it reads fewer columns or a distance below 4, then
// the mesh-count form.
bool EngineObjectColumns(const std::string& line, float& distance, uint32_t& flags) {
    int id = 0;
    char model[24] = {};
    char txd[24] = {};
    int read =
        std::sscanf(line.c_str(), "%d %23s %23s %f %u", &id, model, txd, &distance, &flags);
    if (read == 5 && distance >= 4.0f) {
        return true;
    }
    int meshes = 0;
    read = std::sscanf(line.c_str(), "%d %23s %23s %d %f %u", &id, model, txd, &meshes, &distance,
                       &flags);
    return read == 6 && meshes == 1;
}

void TestIdeLines() {
    using registry::AssetType;
    Check(Tail(kInfernus, AssetType::kVehicle) ==
              "car INFERNUS INFERNU null executive 5 0 0 -1 0.7 0.7 0",
          "vehicle line: " + Tail(kInfernus, AssetType::kVehicle));
    Check(Tail(R"({"vehicleType":"bike","gameName":"PCJ","vehicleClass":"motorbike",
                  "frequency":10,"handling":{"legacyName":"PCJ600"},
                  "wheels":{"bikeSteerAngle":30},"extraRules":[{"rule":"maybeHide",
                  "extras":[1,2]}],"animationBlock":"bikes"})",
               AssetType::kVehicle) == "bike PCJ600 PCJ bikes motorbike 10 0 3f10 30 0.7 0.7 -1",
          "bike line: steer angle and comprules");
    Check(Tail(R"({"pedType":"CIVMALE","statType":"STAT_SENSIBLE_GUY","animGroup":"man",
                  "carsCanDrive":["normal","taxi"],"flags":["buysDrugs"],
                  "animationBlock":"man","radio":["kRose","sfUr"],
                  "voice":{"type":"PED_TYPE_GEN","min":"VOICE_GEN_MALE01",
                  "max":"VOICE_GEN_MALE01"}})",
               AssetType::kPed) == "CIVMALE STAT_SENSIBLE_GUY man 41 1 man 1 4 PED_TYPE_GEN "
                                   "VOICE_GEN_MALE01 VOICE_GEN_MALE01",
          "ped line");
    Check(Tail(R"({"drawDistance":250,"flags":["dontReceiveShadows"],"timeOn":5,"timeOff":22})",
               AssetType::kTimedObject) == "250 128 5 22",
          "timed object line");
    Check(Tail(R"({"drawDistance":30,"animationBlock":"rifle"})", AssetType::kWeapon) ==
              "rifle 1 30 0",
          "weapon line");
    Check(Tail(R"({"drawDistance":70,"flags":["unknownFlag"]})", AssetType::kObject)
                  .rfind("error:", 0) == 0,
          "an unknown flag is an error");
    Check(Tail(R"({"drawDistance":70,"flags":["road"],"legacyFlags":65538})",
               AssetType::kObject) == "70 65539",
          "legacyFlags join the named bits unchanged");
    Check(Tail(R"({"drawDistance":90,"flags":["drawLast"],"legacyFlags":32,
                  "animationBlock":"door"})",
               AssetType::kAnimatedObject) == "door 90 36",
          "animated object line keeps bit 0x20 through legacyFlags");
    const std::string small = Tail(R"({"drawDistance":2.5,"flags":["tree"]})", AssetType::kObject);
    Check(small == "1 2.5 8192", "a draw distance below 4 uses the mesh-count form: " + small);
    float distance = 0.0f;
    uint32_t flags = 0;
    Check(EngineObjectColumns("1 m t " + small, distance, flags) && distance == 2.5f &&
              flags == 0x2000,
          "LoadObject reads the draw distance and flags of the mesh-count form");
    Check(EngineObjectColumns("1 m t " + Tail(R"({"drawDistance":300})", AssetType::kObject),
                              distance, flags) &&
              distance == 300.0f && flags == 0,
          "LoadObject reads the short form");
    Check(Tail(R"({"drawDistance":1,"flags":[],"timeOn":20,"timeOff":6})",
               AssetType::kTimedObject) == "1 1 0 20 6",
          "timed object below 4 uses the mesh-count form");
    Check(Tail(R"({"drawDistance":2,"animationBlock":null})", AssetType::kWeapon) ==
              "null 1 2 0",
          "weapon lines take any draw distance");
    Check(registry::ComposeIdeLine(411, "infernus", "infernus", "car X") ==
              "411 infernus infernus car X",
          "line composition");
}

void TestIdAllocation() {
    Check(registry::AllocateId({}) == 11682, "allocation starts in the largest vanilla gap");
    std::set<int32_t> used;
    for (int32_t id = 11682; id <= 12799; ++id) {
        used.insert(id);
    }
    Check(registry::AllocateId(used) == 6526, "then the other gaps in ascending order");
    for (int32_t id = 0; id <= 18199; ++id) {
        used.insert(id);
    }
    Check(registry::AllocateId(used) == 18631, "the SA-MP object range comes last");
    Check(registry::IsReservedId(0) && registry::IsReservedId(999) &&
              registry::IsReservedId(2000) && !registry::IsReservedId(18631),
          "reserved IDs");

    const std::wstring root = TemporaryDirectory(L"ids");
    std::vector<std::string> notes;
    registry::IdTable table;
    Check(table.Load(root + L"\\ids.json", notes), "a missing ids.json is empty");
    table.Assign("vehicles/newcar", 18631);
    Check(table.Save(root + L"\\ids.json"), "ids.json written");
    registry::IdTable loaded;
    Check(loaded.Load(root + L"\\ids.json", notes) && loaded.Find("vehicles/newcar") == 18631,
          "ids.json round trip");
}

void TestGlbFacts() {
    const std::wstring root = TemporaryDirectory(L"glb");
    WriteFile(root + L"\\car.glb", MakeGlb(kVariantsGlb));
    registry::GlbFacts facts;
    std::string error;
    Check(registry::ReadGlbFacts(root + L"\\car.glb", facts, error) && facts.variants == 3,
          "paintjob variants are counted: " + error);
    registry::GlbFacts decoded;
    Check(registry::DecodeGlbFacts(registry::EncodeGlbFacts(facts), decoded) &&
              decoded.variants == 3,
          "glb facts round trip");
}

bool HasNote(const std::vector<std::string>& notes, const std::string& text) {
    for (const std::string& note : notes) {
        if (note.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::wstring MakeRegistryGame() {
    const std::wstring game = TemporaryDirectory(L"registry");
    const std::wstring base = game + L"\\content\\base\\vehicles";
    WriteFile(base + L"\\infernus\\asset.json", kInfernus);
    WriteFile(base + L"\\infernus\\infernus.glb", MakeGlb(kVariantsGlb));
    std::string replaced = kInfernus;
    replaced.replace(replaced.find("\"frequency\": 5"), 14, "\"frequency\": 9");
    WriteFile(game + L"\\mods\\replace\\vehicles\\infernus\\asset.json", replaced);
    WriteFile(game + L"\\mods\\replace\\vehicles\\infernus\\infernus.glb", MakeGlb("{}"));
    WriteFile(game + L"\\mods\\newcar\\vehicles\\newcar\\asset.json", kNewCar);
    WriteFile(game + L"\\mods\\newcar\\vehicles\\newcar\\newcar.glb", MakeGlb("{}"));
    // A broken copy in the highest layer falls back to the one below it.
    WriteFile(game + L"\\mods\\zbroken\\vehicles\\infernus\\asset.json", "{ not json");
    WriteFile(game + L"\\mods\\zbroken\\vehicles\\duplicate\\asset.json", kNewCar);
    WriteFile(game + L"\\mods\\zbroken\\vehicles\\duplicate\\duplicate.glb", MakeGlb("{}"));
    std::string clash = kNewCar;
    WriteFile(game + L"\\mods\\zbroken\\vehicles2\\newcar\\asset.json", clash);
    WriteFile(game + L"\\mods\\zbroken\\vehicles2\\newcar\\newcar.glb", MakeGlb("{}"));
    // An engine name with a character logical paths do not allow.
    const std::wstring planter = game + L"\\content\\base\\objects\\vegepart\\kb_planter_bush";
    WriteFile(planter + L"\\asset.json",
              R"({"formatVersion": 1, "type": "object", "legacyId": 3533, "drawDistance": 100,)"
              R"( "textureDictionary": "vegepart", "modelName": "kb_planter+bush"})");
    WriteFile(planter + L"\\kb_planter_bush.glb", MakeGlb("{}"));
    // New vehicles that name no handling.cfg line: one with a basedOn
    // vehicle, one without (no line), one with a partial car group.
    const std::string named = "{\"legacyName\": \"INFERNUS\"}";
    std::string ownLine = kNewCar;
    ownLine.replace(ownLine.find(named), named.size(), "{}");
    WriteFile(game + L"\\mods\\zextra\\vehicles\\ownline\\asset.json", ownLine);
    WriteFile(game + L"\\mods\\zextra\\vehicles\\ownline\\ownline.glb", MakeGlb("{}"));
    std::string boat = ownLine;
    const std::string parent = "\"basedOn\":\n  \"vehicles/infernus\",";
    boat.replace(boat.find(parent), parent.size(), "");
    boat.replace(boat.find("automobile"), 10, "boat");
    WriteFile(game + L"\\mods\\zextra\\vehicles\\newboat\\asset.json", boat);
    WriteFile(game + L"\\mods\\zextra\\vehicles\\newboat\\newboat.glb", MakeGlb("{}"));
    std::string partial = kNewCar;
    partial.replace(partial.find(named), named.size(), "{\"mass\": 1400}");
    WriteFile(game + L"\\mods\\zextra\\vehicles\\partial\\asset.json", partial);
    WriteFile(game + L"\\mods\\zextra\\vehicles\\partial\\partial.glb", MakeGlb("{}"));
    // A basedOn chain through a new vehicle.
    std::string grandchild = kNewCar;
    grandchild.replace(grandchild.find("vehicles/infernus"), 17, "vehicles/newcar");
    WriteFile(game + L"\\mods\\zextra\\vehicles\\grandcar\\asset.json", grandchild);
    WriteFile(game + L"\\mods\\zextra\\vehicles\\grandcar\\grandcar.glb", MakeGlb("{}"));
    // A vehicle with a vanilla ID must name its line.
    std::string unnamed = kInfernus;
    unnamed.replace(unnamed.find("411"), 3, "415");
    unnamed.replace(unnamed.find(named), named.size(), "{}");
    WriteFile(base + L"\\cheetah\\asset.json", unnamed);
    WriteFile(base + L"\\cheetah\\cheetah.glb", MakeGlb("{}"));
    return game;
}

const registry::Asset* Build(const std::wstring& game, registry::AssetRegistry& assets,
                             std::vector<std::string>& notes) {
    const std::vector<vfs::Layer> layers = vfs::DiscoverLayers(game, game + L"\\cache", notes);
    vfs::FileIndex index;
    index.Build(layers, notes);
    vfs::IndexCache cache;
    cache.Load(game + L"\\cache\\index.bin");
    registry::IdTable ids;
    ids.Load(game + L"\\mods\\ids.json", notes);
    assets.Build(index, cache, ids, notes);
    cache.Save(game + L"\\cache\\index.bin");
    ids.Save(game + L"\\mods\\ids.json");
    return assets.FindByPath("vehicles/newcar");
}

void TestRegistry() {
    const std::wstring game = MakeRegistryGame();
    std::vector<std::string> notes;
    registry::AssetRegistry assets;
    const registry::Asset* newCar = Build(game, assets, notes);
    for (const std::string& note : notes) {
        std::printf("    note: %s\n", note.c_str());
    }
    const registry::Asset* infernus = assets.FindById(411);
    Check(infernus && infernus->layerName == "replace",
          "a broken copy falls back to the next layer");
    Check(infernus && infernus->ideTail.find("executive 9") != std::string::npos,
          "the replacing manifest's data is used");
    Check(infernus && infernus->paintjobs == 0, "the replacing glb's variants are counted");
    Check(infernus && infernus->lower.size() == 1 && infernus->lower[0].layerName == "base",
          "the lower layer's copy is kept for a glb that cannot be built");
    const registry::Asset* lowered = assets.UseLowerSource(411);
    Check(lowered && lowered->layerName == "base" && lowered->lower.empty() &&
              lowered->glbPath.find(L"content\\base") != std::wstring::npos &&
              !assets.UseLowerSource(411),
          "the model moves to the lower layer's glb once");
    Check(newCar && newCar->Id() == 11682 && newCar->newId, "a new path gets a new ID");
    Check(newCar && newCar->parentId == 411, "basedOn resolves to the parent ID");
    const registry::Asset* grandcar = assets.FindByPath("vehicles/grandcar");
    Check(newCar && grandcar && grandcar->parentId == newCar->Id() &&
              assets.VanillaVehicleParent(*grandcar) == 411,
          "the basedOn chain ends at the vanilla vehicle");
    const registry::Asset* duplicate = assets.FindByPath("vehicles/duplicate");
    Check(duplicate && duplicate->Id() == 11683, "a second new path gets the next ID");
    Check(assets.FindByPath("vehicles2/newcar") == nullptr, "a duplicate model name is rejected");
    const registry::Asset* planter = assets.FindById(3533);
    Check(planter && planter->modelName == "kb_planter+bush" && !planter->glbPath.empty(),
          "modelName names the model; the glb follows the path segment");
    const registry::Asset* ownLine = assets.FindByPath("vehicles/ownline");
    Check(ownLine && ownLine->handlingName == "INFERNUS" &&
              ownLine->ideTail.find(" INFERNUS ") != std::string::npos &&
              ownLine->handlingUse == registry::HandlingUse::kLine,
          "a new vehicle without legacyName names its parent's handling line");
    const registry::Asset* newBoat = assets.FindByPath("vehicles/newboat");
    Check((!newBoat || newBoat->ids.empty()) &&
              HasNote(notes, "needs handling.legacyName or a basedOn vehicle"),
          "a new vehicle without legacyName or parent is absent");
    const registry::Asset* partial = assets.FindByPath("vehicles/partial");
    Check(!partial && HasNote(notes, "handling turnMass is missing or invalid"),
          "a partial handling group rejects the manifest");
    const registry::Asset* cheetah = assets.FindById(415);
    Check(!cheetah, "a vanilla ID without legacyName is absent");

    registry::AssetRegistry again;
    notes.clear();
    const registry::Asset* reloaded = Build(game, again, notes);
    Check(reloaded && reloaded->Id() == 11682, "the new ID persists through mods\\ids.json");
}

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

// A vehicle manifest: a vanilla ID or none (-1), basedOn or none, and the
// members of its handling object.
std::string VehicleManifest(const std::string& type, int32_t id, const std::string& basedOn,
                            const std::string& handling) {
    return R"({"formatVersion": 1, "type": "vehicle", "vehicleType": ")" + type + "\"," +
           (id >= 0 ? "\"legacyId\": " + std::to_string(id) + "," : std::string()) +
           (basedOn.empty() ? std::string() : "\"basedOn\": \"" + basedOn + "\",") +
           R"("gameName": "CAR", "vehicleClass": "normal", "frequency": 1, "handling": {)" +
           handling + "}}";
}

void WriteVehicle(const std::wstring& layer, const std::string& name,
                  const std::string& manifest) {
    const std::wstring directory = layer + L"\\vehicles\\" + std::wstring(name.begin(), name.end());
    WriteFile(directory + L"\\asset.json", manifest);
    WriteFile(directory + L"\\" + std::wstring(name.begin(), name.end()) + L".glb",
              MakeGlb("{}"));
}

// The handling plan (format.md 7.7): a changed line that one vehicle uses
// is written over, a shared one gives records of its own, new vehicles
// build over a line and use records of their own only for other values,
// two-wheelers need a bike record and 46 vehicles at most get own records.
void TestHandlingPlan() {
    const std::wstring game = TemporaryDirectory(L"handling");
    const std::wstring base = game + L"\\content\\base";
    const std::wstring mod = game + L"\\mods\\cars";
    const std::string infernus = R"("legacyName": "INFERNUS",)" + CarGroup(1400);
    const std::string glendale = R"("legacyName": "GLENDALE",)" + CarGroup(1600);
    WriteVehicle(base, "infernus", VehicleManifest("automobile", 411, "", infernus));
    WriteVehicle(base, "glendale", VehicleManifest("automobile", 466, "", glendale));
    WriteVehicle(base, "glenshit", VehicleManifest("automobile", 604, "", glendale));
    WriteVehicle(base, "pcj600",
                 VehicleManifest("bike", 461, "", R"("legacyName": "PCJ600",)" + CarGroup(500) +
                                                      "," + kBikeGroup));
    WriteVehicle(mod, "infernus",
                 VehicleManifest("automobile", 411, "", R"("legacyName": "INFERNUS",)" +
                                                            CarGroup(1500)));
    WriteVehicle(mod, "glendale",
                 VehicleManifest("automobile", 466, "", R"("legacyName": "GLENDALE",)" +
                                                            CarGroup(1700)));
    WriteVehicle(mod, "same", VehicleManifest("automobile", -1, "vehicles/glenshit", ""));
    WriteVehicle(mod, "own", VehicleManifest("automobile", -1, "vehicles/glenshit",
                                             CarGroup(2000)));
    WriteVehicle(mod, "chain", VehicleManifest("automobile", -1, "vehicles/same", ""));
    WriteVehicle(mod, "nobike", VehicleManifest("bike", -1, "vehicles/infernus", ""));
    WriteVehicle(mod, "bike", VehicleManifest("bike", -1, "", R"("legacyName": "PCJ600")"));
    WriteVehicle(mod, "badline", VehicleManifest("automobile", -1, "", R"("legacyName": "FOO")"));
    WriteVehicle(base, "admiral",
                 VehicleManifest("automobile", 445, "", R"("legacyName": "ADMIRAL",)" +
                                                            CarGroup(1650)));
    WriteVehicle(mod, "admiral",
                 VehicleManifest("automobile", 445, "", R"("legacyName": "ZZLINE",)" +
                                                            CarGroup(1650)));
    std::vector<std::string> notes;
    registry::AssetRegistry assets;
    Build(game, assets, notes);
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

    const std::wstring many = game + L"\\mods\\many";
    for (int i = 0; i < 47; ++i) {
        WriteVehicle(many, "many" + std::to_string(i),
                     VehicleManifest("automobile", -1, "vehicles/glenshit", CarGroup(3000 + i)));
    }
    notes.clear();
    registry::AssetRegistry full;
    Build(game, full, notes);
    size_t own = 0;
    for (const registry::Asset& asset : full.Assets()) {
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
    const std::wstring mod = game + L"\\content\\base";
    const auto withColours = [](const std::string& colours) {
        std::string manifest = VehicleManifest("automobile", -1, "", R"("legacyName": "X")");
        manifest.insert(manifest.find("\"handling\""), "\"colors\": " + colours + ", ");
        return manifest;
    };
    WriteVehicle(mod, "pairs", withColours("[[1, 2], [3, 4]]"));
    WriteVehicle(mod, "quads", withColours("[[1, 2, 3, 255]]"));
    WriteVehicle(mod, "three", withColours("[[1, 2, 3]]"));
    WriteVehicle(mod, "mixed", withColours("[[1, 2], [1, 2, 3, 4]]"));
    WriteVehicle(mod, "byte", withColours("[[256, 1]]"));
    std::vector<std::string> notes;
    registry::AssetRegistry assets;
    Build(game, assets, notes);
    const registry::Asset* pairs = assets.FindByPath("vehicles/pairs");
    Check(pairs && pairs->colors.size() == 2 && assets.FindByPath("vehicles/quads"),
          "pairs and quadruples of byte indices are accepted");
    Check(!assets.FindByPath("vehicles/three") && !assets.FindByPath("vehicles/mixed") &&
              !assets.FindByPath("vehicles/byte") &&
              HasNote(notes, "colors needs combinations of 2 or of 4 palette indices 0-255"),
          "other colours reject the manifest");

    std::string column;
    std::string error;
    Check(registry::IdeGameName("MY CAR", column, error) && column == "MY_CAR",
          "a space of the game name is written as _");
    Check(!registry::IdeGameName("A,B", column, error) &&
              !registry::IdeGameName("TOOLONGX", column, error) &&
              !registry::IdeGameName("", column, error),
          "a comma, an empty or an over-long game name is rejected");
}

registry::Asset Vehicle(const std::string& name, int32_t id,
                        const std::vector<std::string>& upgrades) {
    registry::Asset asset;
    asset.path = "vehicles/" + name;
    asset.key = asset.path;
    asset.modelName = name;
    asset.type = registry::AssetType::kVehicle;
    asset.ids = {id};
    asset.layerName = "base";
    for (const std::string& part : upgrades) {
        asset.upgrades.push_back("vehicles/upgrades/" + part);
    }
    return asset;
}

registry::Asset Part(const std::string& name, int32_t id, const std::string& slot) {
    registry::Asset asset;
    asset.path = "vehicles/upgrades/" + name;
    asset.key = asset.path;
    asset.modelName = name;
    asset.type = registry::AssetType::kUpgrade;
    asset.ids = {id};
    asset.layerName = "base";
    asset.upgrade.slot = slot;
    return asset;
}

// Vehicles and parts covering own lists, wheel sets, links, a sold part and an
// overfull vehicle.
std::vector<registry::Asset> UpgradeAssets() {
    std::vector<registry::Asset> assets = {
        Vehicle("elegy", 562, {"spl_a", "exh_a", "spl_a"}),
        Vehicle("infernus", 411, {"nto_b_s"}),
        Vehicle("plain", 400, {}),
        Vehicle("full", 401, {}),
        Part("hydralics", 1087, "hydraulics"),
        Part("stereo", 1086, "stereo"),
        Part("spl_a", 1000, "spoiler"),
        Part("exh_a", 1001, "exhaust"),
        Part("nto_b_s", 1009, "nitro"),
        Part("wg_l_a", 1003, "wingLeft"),
        Part("wg_r_a", 1004, "wingRight"),
        Part("wheel_a", 1025, "wheel"),
        Part("wheel_b", 1073, "wheel"),
        Part("new_spoiler", 11700, "spoiler"),
        Part("new_wheel", 11701, "wheel"),
    };
    for (int i = 0; i < 17; ++i) {
        const std::string name = "part" + std::to_string(i);
        assets[3].upgrades.push_back("vehicles/upgrades/" + name);
        assets.push_back(Part(name, 12000 + i, "roof"));
    }
    for (registry::Asset& asset : assets) {
        registry::UpgradePart& part = asset.upgrade;
        if (asset.modelName == "wg_l_a") {
            part.linked = "vehicles/upgrades/wg_r_a";
        } else if (asset.modelName == "wg_r_a") {
            part.linked = "vehicles/upgrades/wg_l_a";
        } else if (asset.modelName == "wheel_a") {
            part.wheelSets = {{0, 1}};
        } else if (asset.modelName == "wheel_b") {
            part.wheelSets = {{0, 0}, {1, -1}};
        } else if (asset.modelName == "new_wheel") {
            part.wheelSets = {{0, -1}};
        } else if (asset.modelName == "exh_a") {
            part.vehicles = {"vehicles/elegy"};
        } else if (asset.modelName == "new_spoiler") {
            part.vehicles = {"vehicles/elegy", "vehicles/missing"};
            part.sold = true;
            part.price = 1234;
            part.garages = {"wheelArchAngels"};
        }
    }
    return assets;
}

// The tables the loader writes where the game reads carmods.dat (format.md
// 7.4): vehicle lists with hydraulics and stereo last, wheel sets by
// position, linked pairs once, and the limits of the engine's arrays.
void TestUpgradeTables() {
    const std::vector<registry::Asset> assets = UpgradeAssets();
    const registry::AssetFinder find = [&assets](std::string_view path) {
        for (const registry::Asset& asset : assets) {
            if (asset.path == path) {
                return &asset;
            }
        }
        return static_cast<const registry::Asset*>(nullptr);
    };
    registry::UpgradeTables tables;
    std::vector<std::string> notes;
    registry::BuildUpgradeTables(assets, find, tables, notes);
    const auto list = [&tables](int32_t vehicle) {
        for (const registry::VehicleUpgradeList& entry : tables.vehicles) {
            if (entry.vehicleId == vehicle) {
                return entry.parts;
            }
        }
        return std::vector<int32_t>{-1};
    };
    Check(list(562) == std::vector<int32_t>({1000, 1001, 1000, 11700, 1087, 1086}),
          "a vehicle takes its own parts as listed, twice when named twice, then the other "
          "parts naming it, then hydraulics and stereo");
    Check(list(411) == std::vector<int32_t>({1009, 1087, 1086}),
          "hydraulics and stereo join every vehicle that takes a part");
    Check(list(400) == std::vector<int32_t>({-1}), "a vehicle without parts gets no list");
    Check(list(401).size() == 18 && HasNote(notes, "part16 is left out"),
          "a vehicle takes 16 parts besides hydraulics and stereo");
    Check(HasNote(notes, "vehicles names vehicles/missing"),
          "vehicles naming no vehicle asset is reported");
    Check(tables.wheelSets[0] == std::vector<int32_t>({1073, 1025, 11701}) &&
              tables.wheelSets[1] == std::vector<int32_t>({1073}) && tables.wheelSets[2].empty(),
          "wheel sets hold positioned wheels in order, then the others");
    Check(tables.links.size() == 1 && tables.links[0] == std::make_pair(1003, 1004),
          "a pair named on both parts is linked once");
    bool exhaust = false;
    bool spoiler = false;
    for (const registry::UpgradePartFlags& part : tables.parts) {
        exhaust = exhaust || (part.id == 1001 && part.carMod == 19 && part.replacesPart);
        spoiler = spoiler || (part.id == 11700 && part.carMod == 6 && !part.replacesPart);
    }
    Check(exhaust && spoiler, "slots map to the engine's CarMod values");
    Check(tables.shop.size() == 1 && tables.shop[0].id == 11700 && tables.shop[0].price == 1234 &&
              tables.shop[0].name == "new_spoiler" && tables.shop[0].garages == 4,
          "a sold part is a shop item named after its model by default");
}

}  // namespace

void RunRegistryTests() {
    std::printf("registry\n");
    TestIdeLines();
    TestIdAllocation();
    TestGlbFacts();
    TestRegistry();
    TestHandlingPlan();
    TestVehicleColumns();
    TestUpgradeTables();
}

}  // namespace tests
