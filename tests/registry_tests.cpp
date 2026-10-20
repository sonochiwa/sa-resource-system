#include "registry_tests.h"

#include "core/code_patch.h"
#include "core/json.h"
#include "game/loader_addresses.h"
#include "registry/asset_registry.h"
#include "registry/glb_facts.h"
#include "registry/id_table.h"
#include "registry/ide_lines.h"
#include "test_support.h"
#include "vehicle/vehicle_classes.h"
#include "vfs/asset_paths.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace tests {
namespace {

void TestFakeHeliParserPatch() {
    auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE,
                                                   PAGE_READWRITE));
    Check(page != nullptr, "allocate an isolated parser patch page");
    if (!page) {
        return;
    }
    core::CodeSite original = game::kFakeHeliType;
    core::CodeSite corrected = game::kCorrectFakeHeliType;
    original.address = corrected.address = reinterpret_cast<uintptr_t>(page);
    std::memcpy(page, original.bytes, original.size);
    DWORD previous = 0;
    const bool protectedPage = VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &previous) != 0;
    Check(protectedPage, "make the parser fixture read-only executable code");
    if (protectedPage) {
        const int32_t type = static_cast<int32_t>(vehicle::VehicleClass::kRcHeli);
        Check(core::PatchCode(original, game::kFakeHeliTypeOperand, &type, sizeof(type)) &&
                  core::VerifySite(corrected),
              "the fake heli patch changes only its checked type operand to rcHeli");
        MEMORY_BASIC_INFORMATION info = {};
        Check(VirtualQuery(page, &info, sizeof(info)) == sizeof(info) &&
                  info.Protect == PAGE_EXECUTE_READ,
              "the parser patch restores executable page protection");
        Check(!core::PatchCode(original, game::kFakeHeliTypeOperand, &type, sizeof(type)) &&
                  core::VerifySite(corrected),
              "an already corrected branch is not overwritten by the original-byte patch");
        const bool writable = VirtualProtect(page, 4096, PAGE_READWRITE, &previous) != 0;
        Check(writable,
              "make the isolated branch writable for conflicting-patch fixtures");
        for (size_t i = 0; writable && i < original.size; ++i) {
            std::memcpy(page, original.bytes, original.size);
            page[i] ^= 1;
            const std::vector<uint8_t> before(page, page + original.size);
            Check(!core::PatchCode(original, game::kFakeHeliTypeOperand, &type, sizeof(type)) &&
                      std::memcmp(page, before.data(), before.size()) == 0,
                  "a changed parser comparison or instruction refuses the complete patch");
        }
    }
    Check(VirtualFree(page, 0, MEM_RELEASE) != 0, "release the isolated parser patch page");
}

// The infernus data of the format examples, shortened to the columns
// the IDE line needs.
const char kInfernus[] = R"({
  "legacyId": 411, "vehicleType": "automobile",
  "gameName": "INFERNU", "animationBlock": null, "vehicleClass": "executive",
  "frequency": 5, "legacyFlags": 0, "extraRules": [],
  "wheels": {"model": null, "scaleFront": 0.7, "scaleRear": 0.7, "upgradeClass": 0},
  "colors": [[12, 1], [64, 1]], "handling": {"legacyName": "INFERNUS"}
})";

const char kNewCar[] = R"({
  "vehicleType": "automobile", "basedOn":
  "vehicles/infernus", "gameName": "NEWCAR", "vehicleClass": "executive", "frequency": 0,
  "handling": {"legacyName": "INFERNUS"}
})";

const char kVariants[] = R"("extensions":{"KHR_materials_variants":)"
                         R"({"variants":[{"name":"a"},{"name":"b"},{"name":"c"}]}})";

core::JsonValue Parse(const char* text) {
    core::JsonValue value;
    std::string error;
    core::ParseJson(text, std::char_traits<char>::length(text), value, error);
    return value;
}

std::string Tail(const char* data, registry::AssetType type) {
    std::string tail;
    std::string error;
    const registry::IdLookup lookup = [](std::string_view) { return 1025; };
    if (!registry::BuildIdeTail(Parse(data), type, lookup, tail, error)) {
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
    Check(Tail(R"({"drawDistance":70,"legacyFlags":4096})", AssetType::kObject)
                  .find("which flags names damageable") != std::string::npos,
          "a named bit in legacyFlags is an error");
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
    WriteFile(root + L"\\car.glb", AssetGlb(kInfernus, kVariants));
    registry::GlbFacts facts;
    std::string error;
    Check(registry::ReadGlbFacts(root + L"\\car.glb", facts, error) && facts.variants == 3 &&
              facts.roots == 1,
          "paintjob variants and the root are found: " + error);
    core::JsonValue data;
    Check(registry::ParseAssetData(facts, data, error) && data.NumberOr("legacyId", 0) == 411 &&
              data.StringOr("role", "") == "root",
          "the asset data is the root node's extras.gtasa: " + error);
    registry::GlbFacts decoded;
    Check(registry::DecodeGlbFacts(registry::EncodeGlbFacts(facts), decoded) &&
              decoded.variants == 3 && decoded.roots == 1 && decoded.rootData == facts.rootData,
          "glb facts round trip");
    // Nodes may come in any order, with strings that hold braces and escapes,
    // and extras that are no object; only a gtasa that names the root role
    // counts.
    const std::string json =
        R"({"nodes":[{"name":"a\"}{","extras":"text"},{"extras":{"gtasa":{"boneId":3}}},)"
        R"({"extras":{"other":{"role":"root"},"gtasa":{"role":"root","drawDistance":7}}},)"
        R"({"extras":{"gtasa":{"role":"root"}}}],"asset":{"version":"2.0"}})";
    Check(registry::ScanGlbJson(json.data(), json.size(), facts, error) && facts.roots == 2 &&
              facts.rootData == R"({"role":"root","drawDistance":7})" && facts.variants == 0,
          "the scan finds every root and keeps the first one's data");
    Check(!registry::ParseAssetData(facts, data, error) &&
              error.find("2 nodes have role root") != std::string::npos,
          "two roots give no asset data");
    const std::string rootless = R"({"nodes":[{"name":"a"}]})";
    Check(registry::ScanGlbJson(rootless.data(), rootless.size(), facts, error) &&
              !registry::ParseAssetData(facts, data, error) &&
              error.find("no node has role root") != std::string::npos,
          "a glb without a root carries no asset data");
    const std::string broken = R"({"nodes":[{"extras":{"gtasa":{)";
    Check(!registry::ScanGlbJson(broken.data(), broken.size(), facts, error),
          "a broken JSON chunk is rejected");
}

// format.md 3: the folder decides the type; in objects the data does.
void TestAssetTypes() {
    using registry::AssetType;
    using vfs::AssetCategory;
    Check(vfs::AssetCategoryOf("vehicles/infernus.glb") == AssetCategory::kVehicles &&
              vfs::AssetCategoryOf("Vehicles/Upgrades/spl_a_l_b.GLB") ==
                  AssetCategory::kUpgrades &&
              vfs::AssetCategoryOf("objects/gta3/a/b.glb") == AssetCategory::kObjects &&
              vfs::AssetCategoryOf("cutscene/models/csbravura.glb") ==
                  AssetCategory::kCutsceneModels &&
              vfs::AssetCategoryOf("clothes/models/hat.glb") == AssetCategory::kClothes,
          "the category folders hold asset glbs");
    Check(vfs::AssetCategoryOf("plants/grass0_1.glb") == AssetCategory::kNone &&
              vfs::AssetCategoryOf("vehicles/infernus.png") == AssetCategory::kNone &&
              vfs::AssetCategoryOf("vehicles/.glb") == AssetCategory::kNone &&
              vfs::AssetCategoryOf("cutscene/intro1a/intro1a.glb") == AssetCategory::kNone,
          "other glbs and files are no assets");
    Check(vfs::AssetPathOf("vehicles/infernus.glb") == "vehicles/infernus",
          "the asset path is the glb's path without .glb");
    Check(registry::TypeOf(AssetCategory::kObjects, Parse(R"({"drawDistance":5,"timeOn":20,)"
                                                          R"("timeOff":6})")) ==
                  AssetType::kTimedObject &&
              registry::TypeOf(AssetCategory::kObjects,
                               Parse(R"({"drawDistance":5,"animationBlock":null})")) ==
                  AssetType::kAnimatedObject &&
              registry::TypeOf(AssetCategory::kObjects, Parse(R"({"drawDistance":5})")) ==
                  AssetType::kObject &&
              registry::TypeOf(AssetCategory::kObjects, Parse(R"({"loadedByName":true})")) ==
                  AssetType::kClump,
          "objects: timed, animated, plain, else a clump");
    Check(registry::TypeOf(AssetCategory::kPeds, Parse(R"({"drawDistance":5})")) ==
                  AssetType::kPed &&
              registry::TypeOf(AssetCategory::kCutsceneModels, Parse("{}")) == AssetType::kClump,
          "other folders decide the type alone");
}

std::wstring MakeRegistryGame() {
    const std::wstring game = TemporaryDirectory(L"registry");
    const std::wstring base = game + L"\\content\\vehicles";
    WriteFile(base + L"\\infernus.glb", AssetGlb(kInfernus, kVariants));
    std::string replaced = kInfernus;
    replaced.replace(replaced.find("\"frequency\": 5"), 14, "\"frequency\": 9");
    WriteFile(game + L"\\mods\\replace\\vehicles\\infernus.glb", AssetGlb(replaced));
    WriteFile(game + L"\\mods\\newcar\\vehicles\\newcar.glb", AssetGlb(kNewCar));
    // A broken copy in the highest layer falls back to the one below it, and
    // so does a copy without asset data (a glb exported without custom
    // properties).
    WriteFile(game + L"\\mods\\zbroken\\vehicles\\infernus.glb", MakeGlb("{ not json"));
    WriteFile(game + L"\\mods\\zrootless\\vehicles\\infernus.glb",
              MakeGlb(R"({"asset":{"version":"2.0"},"nodes":[{"name":"infernus"}]})"));
    WriteFile(game + L"\\mods\\zbroken\\vehicles\\duplicate.glb", AssetGlb(kNewCar));
    WriteFile(game + L"\\mods\\zbroken\\vehicles\\more\\newcar.glb", AssetGlb(kNewCar));
    // A vanilla engine name with a '+', and a name with a space, which no IDE
    // line can carry.
    const std::string object =
        R"({"legacyId": 3533, "drawDistance": 100, "textureDictionary": "vegepart"})";
    WriteFile(game + L"\\content\\objects\\vegepart\\kb_planter+bush.glb", AssetGlb(object));
    std::string spaced = object;
    spaced.replace(spaced.find("3533"), 4, "19001");
    WriteFile(game + L"\\mods\\zextra\\objects\\my area\\my crate.glb", AssetGlb(spaced));
    // New vehicles that name no handling.cfg line: one with a basedOn
    // vehicle, one without (no line), one with a partial car group.
    const std::string named = "{\"legacyName\": \"INFERNUS\"}";
    std::string ownLine = kNewCar;
    ownLine.replace(ownLine.find(named), named.size(), "{}");
    WriteFile(game + L"\\mods\\zextra\\vehicles\\ownline.glb", AssetGlb(ownLine));
    std::string boat = ownLine;
    const std::string parent = "\"basedOn\":\n  \"vehicles/infernus\",";
    boat.replace(boat.find(parent), parent.size(), "");
    boat.replace(boat.find("automobile"), 10, "boat");
    WriteFile(game + L"\\mods\\zextra\\vehicles\\newboat.glb", AssetGlb(boat));
    std::string partial = kNewCar;
    partial.replace(partial.find(named), named.size(), "{\"mass\": 1400}");
    WriteFile(game + L"\\mods\\zextra\\vehicles\\partial.glb", AssetGlb(partial));
    // A basedOn chain through a new vehicle.
    std::string grandchild = kNewCar;
    grandchild.replace(grandchild.find("vehicles/infernus"), 17, "vehicles/newcar");
    WriteFile(game + L"\\mods\\zextra\\vehicles\\grandcar.glb", AssetGlb(grandchild));
    // A vehicle with a vanilla ID must name its line.
    std::string unnamed = kInfernus;
    unnamed.replace(unnamed.find("411"), 3, "415");
    unnamed.replace(unnamed.find(named), named.size(), "{}");
    WriteFile(base + L"\\cheetah.glb", AssetGlb(unnamed));
    return game;
}

void TestRegistry() {
    const std::wstring game = MakeRegistryGame();
    std::vector<std::string> notes;
    registry::AssetRegistry assets;
    BuildRegistry(game, assets, notes);
    const registry::Asset* newCar = assets.FindByPath("vehicles/newcar");
    for (const std::string& note : notes) {
        std::printf("    note: %s\n", note.c_str());
    }
    const registry::Asset* infernus = assets.FindById(411);
    Check(infernus && infernus->layerName == "replace",
          "a broken copy falls back to the next layer");
    Check(infernus && infernus->ideTail.find("executive 9") != std::string::npos,
          "the replacing glb's data is used");
    Check(infernus && infernus->paintjobs == 0, "the replacing glb's variants are counted");
    Check(infernus && infernus->lower.size() == 1 && infernus->lower[0].layerName == "base",
          "the lower layer's copy is kept for a glb that cannot be built");
    const registry::Asset* lowered = assets.UseLowerSource(411);
    Check(lowered && lowered->layerName == "base" && lowered->lower.empty() &&
              lowered->glbPath.find(L"\\content\\vehicles\\") != std::wstring::npos &&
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
    Check(assets.FindByPath("vehicles/more/newcar") == nullptr,
          "a duplicate model name is rejected");
    Check(HasNote(notes, "zrootless): no node has role root"),
          "a glb without asset data is absent, with the reason");
    const registry::Asset* planter = assets.FindById(3533);
    Check(planter && planter->modelName == "kb_planter+bush" && !planter->glbPath.empty(),
          "the glb's name is the model name, + included");
    Check(assets.FindByPath("objects/my area/my crate") == nullptr &&
              HasNote(notes, "my crate' holds a space"),
          "a model name with a space is rejected; a folder may hold one");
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
          "a partial handling group rejects the asset");
    const registry::Asset* cheetah = assets.FindById(415);
    Check(!cheetah, "a vanilla ID without legacyName is absent");

    registry::AssetRegistry again;
    notes.clear();
    BuildRegistry(game, again, notes);
    const registry::Asset* reloaded = again.FindByPath("vehicles/newcar");
    Check(reloaded && reloaded->Id() == 11682, "the new ID persists through mods\\ids.json");
}

}  // namespace

void RunRegistryTests() {
    std::printf("registry\n");
    TestFakeHeliParserPatch();
    TestIdeLines();
    TestIdAllocation();
    TestGlbFacts();
    TestAssetTypes();
    TestRegistry();
}

}  // namespace tests
