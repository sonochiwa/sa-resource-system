#include "registry_tests.h"

#include "core/json.h"
#include "registry/asset_registry.h"
#include "registry/glb_facts.h"
#include "registry/id_table.h"
#include "registry/ide_lines.h"
#include "test_support.h"
#include "vfs/file_index.h"
#include "vfs/index_cache.h"
#include "vfs/layers.h"

#include <cstdio>
#include <set>
#include <string>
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
    // New vehicles that name no handling.cfg line.
    const std::string named = "{\"legacyName\": \"INFERNUS\"}";
    std::string ownLine = kNewCar;
    ownLine.replace(ownLine.find(named), named.size(), "{\"mass\": 1400}");
    WriteFile(game + L"\\mods\\zextra\\vehicles\\ownline\\asset.json", ownLine);
    WriteFile(game + L"\\mods\\zextra\\vehicles\\ownline\\ownline.glb", MakeGlb("{}"));
    std::string boat = ownLine;
    const std::string parent = "\"basedOn\":\n  \"vehicles/infernus\",";
    boat.replace(boat.find(parent), parent.size(), "");
    boat.replace(boat.find("automobile"), 10, "boat");
    WriteFile(game + L"\\mods\\zextra\\vehicles\\newboat\\asset.json", boat);
    WriteFile(game + L"\\mods\\zextra\\vehicles\\newboat\\newboat.glb", MakeGlb("{}"));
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
              ownLine->ideTail.find(" INFERNUS ") != std::string::npos,
          "a new vehicle without legacyName names its parent's handling line");
    const registry::Asset* newBoat = assets.FindByPath("vehicles/newboat");
    Check(newBoat && newBoat->handlingName == "SPEEDER",
          "a new vehicle without legacyName or parent names a line of its type");
    const registry::Asset* cheetah = assets.FindById(415);
    Check(!cheetah, "a vanilla ID without legacyName is absent");

    registry::AssetRegistry again;
    notes.clear();
    const registry::Asset* reloaded = Build(game, again, notes);
    Check(reloaded && reloaded->Id() == 11682, "the new ID persists through mods\\ids.json");
}

}  // namespace

void RunRegistryTests() {
    std::printf("registry\n");
    TestIdeLines();
    TestIdAllocation();
    TestGlbFacts();
    TestRegistry();
}

}  // namespace tests
