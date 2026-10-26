#include "vfs_tests.h"

#include "test_support.h"
#include "vfs/dictionary_owner.h"
#include "vfs/file_index.h"
#include "vfs/index_cache.h"
#include "vfs/layers.h"
#include "vfs/logical_path.h"
#include "vfs/native_data_path.h"
#include "vfs/native_requirements.h"
#include "vfs/zip_extract.h"

#include <cstdio>
#include <string>
#include <vector>

namespace tests {
namespace {

using vfs::ModSource;

std::vector<std::string> Names(const std::vector<ModSource>& mods) {
    std::vector<std::string> names;
    for (const ModSource& mod : mods) {
        names.push_back(mod.name);
    }
    return names;
}

bool AnyNoteContains(const std::vector<std::string>& notes, const std::string& text) {
    for (const std::string& note : notes) {
        if (note.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

void TestLogicalPaths() {
    Check(vfs::IsValidLogicalPath("vehicles/infernus"), "plain path is valid");
    Check(vfs::IsValidLogicalPath("maps/la/LAe_stream0.ipl"), "dots and case are valid");
    Check(!vfs::IsValidLogicalPath("vehicles//infernus"), "empty segment is invalid");
    Check(!vfs::IsValidLogicalPath("../x"), "parent segment is invalid");
    Check(vfs::IsValidLogicalPath("objects/my area/kb_planter+bush") &&
              vfs::IsValidLogicalPath("objects/dynamic2/CJ_FIREBIN_(L0)"),
          "spaces, + and parentheses are valid");
    Check(!vfs::IsValidLogicalPath("a,b/c"), "a comma, which the game's line reader drops, "
                                             "is invalid");
    Check(!vfs::IsValidLogicalPath("a:b") && !vfs::IsValidLogicalPath("a*b") &&
              !vfs::IsValidLogicalPath("a\tb"),
          "characters Windows file names cannot hold are invalid");
    Check(!vfs::IsValidLogicalPath("maps/x ") && !vfs::IsValidLogicalPath("maps./x"),
          "a segment ending in a space or a dot is invalid");
    Check(!vfs::IsValidLogicalPath("caf\xC3\xA9/x"), "non-ASCII is invalid");
    Check(vfs::DecodeUri("../my%20area/tex%2B1.png") == "../my area/tex+1.png" &&
              vfs::DecodeUri("100%25") == "100%" && vfs::DecodeUri("a%2") == "a%2" &&
              vfs::DecodeUri("a%zz") == "a%zz",
          "uri escapes decode; a broken escape stays as written");
    Check(vfs::PathKey("Maps\\LA\\LAe.IPL") == "maps/la/lae.ipl", "key lowers and turns '\\'");
    Check(vfs::LastSegment("vehicles/infernus") == "infernus", "last segment");
    Check(vfs::ParentPath("vehicles/infernus") == "vehicles", "parent path");
    std::string out;
    Check(vfs::ResolveRelative("vehicles/infernus", "../../textures/shared/a.png", out) &&
              out == "textures/shared/a.png",
          "relative reference climbs");
    Check(!vfs::ResolveRelative("vehicles", "../../x", out), "climbing above the root fails");
}

void TestModOrder() {
    std::vector<std::string> notes;
    const std::vector<ModSource> found = {
        {"zeta", L"", false}, {"Alpha.zip", L"", true}, {"beta", L"", false}};
    Check(Names(vfs::OrderMods(found, nullptr, notes)) ==
              std::vector<std::string>({"Alpha.zip", "beta", "zeta"}),
          "without load-order.json mods load alphabetically, case-insensitively");

    notes.clear();
    const std::vector<std::string> order = {"zeta", "missing", "alpha.zip"};
    Check(Names(vfs::OrderMods(found, &order, notes)) ==
              std::vector<std::string>({"zeta", "Alpha.zip", "beta"}),
          "listed mods first in listed order, then the rest");
    Check(AnyNoteContains(notes, "missing"), "a listed but absent mod is reported");
    Check(AnyNoteContains(notes, "beta is not in load-order.json"), "an unlisted mod is reported");

    notes.clear();
    const std::vector<ModSource> clash = {{"cars", L"", false}, {"cars.zip", L"", true},
                                          {"other", L"", false}};
    Check(Names(vfs::OrderMods(clash, nullptr, notes)) == std::vector<std::string>({"other"}),
          "a folder and a zip with the same name are both dropped");
    Check(AnyNoteContains(notes, "neither is loaded"), "the name clash is an error");
}

void TestZipExtraction() {
    const std::wstring root = TemporaryDirectory(L"zip");
    const std::string big(100000, 'x');
    for (int level : {0, 6}) {
        const std::wstring zip = root + L"\\mod" + std::to_wstring(level) + L".zip";
        Check(WriteZip(zip, {{"vehicles/a.glb", "glb"}, {"data/big.txt", big}}, level),
              "test zip written");
        const std::wstring target = root + L"\\out" + std::to_wstring(level);
        std::string error;
        Check(vfs::ExtractZip(zip, target, error), "extraction succeeds: " + error);
        Check(ReadFile(target + L"\\data\\big.txt") == big,
              level == 0 ? "stored entry is extracted" : "deflated entry is extracted");
        WriteFile(target + L"\\marker.txt", "kept");
        Check(vfs::ExtractZip(zip, target, error) && Exists(target + L"\\marker.txt"),
              "an unchanged zip is not extracted again");
    }
    const std::wstring evil = root + L"\\evil.zip";
    if (WriteZip(evil, {{"../escape.txt", "x"}}, 0)) {
        std::string error;
        Check(!vfs::ExtractZip(evil, root + L"\\evil", error), "an escaping entry is rejected");
        Check(!Exists(root + L"\\escape.txt"), "nothing is written outside the target");
    }
}

const vfs::AssetEntry* FindAsset(const vfs::FileIndex& index, const std::string& path) {
    for (const vfs::AssetEntry& entry : index.Assets()) {
        if (entry.path == path) {
            return &entry;
        }
    }
    return nullptr;
}

void TestZipModRoots() {
    const std::wstring root = TemporaryDirectory(L"zip-roots");
    const wchar_t* folders[] = {L"vehicles", L"peds", L"clothes", L"anims", L"objects",
        L"cutscene", L"weapons", L"textures", L"ui", L"maps", L"collision", L"paths",
        L"recordings", L"scripts", L"data", L"text", L"anim", L"plants", L"VeHiClEs"};
    for (const wchar_t* folder : folders) {
        const std::wstring direct = root + L"\\" + folder;
        WriteFile(direct + L"\\" + folder + L"\\fixture.glb", "glb");
        Check(vfs::ZipModRoot(direct) == direct,
              "a single content folder remains part of the zip's logical path");
    }
    const std::wstring wrapped = root + L"\\wrapped";
    WriteFile(wrapped + L"\\my-mod\\vehicles\\infernus.glb", "glb");
    Check(vfs::ZipModRoot(wrapped) == wrapped + L"\\my-mod", "a mod wrapper is unwrapped");
    WriteFile(wrapped + L"\\README.txt", "readme");
    Check(vfs::ZipModRoot(wrapped) == wrapped, "a root file prevents wrapper unwrapping");

    const std::wstring game = root + L"\\game";
    WriteFile(game + L"\\content\\vehicles\\infernus.glb", "base");
    WriteZip(game + L"\\mods\\direct.zip", {{"vehicles/infernus.glb", "replacement"}}, 6);
    std::vector<std::string> notes;
    const auto layers = vfs::DiscoverLayers(game, game + L"\\cache", notes);
    vfs::FileIndex index;
    index.Build(layers, notes);
    const auto* asset = FindAsset(index, "vehicles/infernus");
    Check(asset && asset->sources.size() == 2 && asset->sources[0].layer == 1,
          "a one-category zip overrides the matching base asset");
}

// A game directory with content and two mods: a folder and a zip whose
// single top-level directory is the mod root.
std::wstring MakeGame() {
    const std::wstring game = TemporaryDirectory(L"game");
    const std::wstring base = game + L"\\content";
    WriteFile(base + L"\\vehicles\\infernus.glb", "glb");
    WriteFile(base + L"\\vehicles\\upgrades\\spl_a_l_b.glb", "part");
    WriteFile(base + L"\\plants\\grass0_1.glb", "plant");
    WriteFile(base + L"\\ui\\hud\\asset.json", "base hud");
    WriteFile(base + L"\\ui\\hud\\radardisc.png", "png");
    WriteFile(base + L"\\data\\handling.cfg", "base handling");
    WriteFile(base + L"\\data\\effects.fxp", "base FX");
    WriteFile(base + L"\\maps\\la\\LAe.IPL", "ipl");
    WriteFile(game + L"\\mods\\cars\\vehicles\\infernus.glb", "mod glb");
    WriteFile(game + L"\\mods\\cars\\data\\handling.cfg", "mod handling");
    WriteFile(game + L"\\mods\\cars\\data\\effects.fxp", "mod FX");
    WriteFile(game + L"\\mods\\cars\\ui\\hud\\fist.png", "partial");
    WriteZip(game + L"\\mods\\zipped.zip",
             {{"zipped/vehicles/newcar.glb", "new"}, {"zipped/data/handling.cfg", "zip"},
              {"zipped/data/effects.fxp", "zip FX"}}, 6);
    WriteFile(game + L"\\mods\\load-order.json", "{\"order\": [\"zipped.zip\", \"cars\"]}");
    return game;
}

void TestFileIndex() {
    const std::wstring game = MakeGame();
    std::vector<std::string> notes;
    const std::vector<vfs::Layer> layers =
        vfs::DiscoverLayers(game, game + L"\\cache", notes);
    Check(layers.size() == 3 && layers[1].name == "zipped.zip" && layers[2].name == "cars",
          "layers follow load-order.json");
    Check(layers.size() == 3 && layers[1].root.find(L"cache\\mods\\zipped.zip\\zipped") !=
                                    std::wstring::npos,
          "a zip with one top directory uses it as the root");

    vfs::FileIndex index;
    index.Build(layers, notes);
    const vfs::FileEntry* handling = index.Find("DATA/Handling.cfg");
    const auto* fx = index.Find("data/effects.fxp");
    Check(fx && fx->layer == 2 && ReadFile(fx->physical) == "mod FX",
          "FX projects follow loose-file override order over ZIP and base copies");
    Check(handling && handling->layer == 2, "the highest layer's loose file wins");
    Check(AnyNoteContains(notes, "data/handling.cfg: cars overrides zipped.zip"),
          "the override is logged");

    const vfs::AssetEntry* infernus = FindAsset(index, "vehicles/infernus");
    Check(infernus && infernus->sources.size() == 2 && infernus->sources[0].layer == 2 &&
              infernus->category == vfs::AssetCategory::kVehicles && !infernus->IsDirectory(),
          "an asset glb is an asset that lists its layers highest first");
    const vfs::FileEntry* glb =
        infernus && !infernus->sources.empty() ? &infernus->sources[0].files.front() : nullptr;
    Check(glb && ReadFile(glb->physical) == "mod glb", "the highest layer's glb comes first");
    const vfs::AssetEntry* part = FindAsset(index, "vehicles/upgrades/spl_a_l_b");
    Check(part && part->category == vfs::AssetCategory::kUpgrades,
          "upgrade parts are assets of their own folder");
    Check(FindAsset(index, "plants/grass0_1") == nullptr &&
              index.Find("plants/grass0_1.glb") != nullptr,
          "a glb outside the category folders is a plain file");
    const vfs::AssetEntry* hud = index.AssetContaining("ui/hud/radardisc.png");
    Check(hud && hud->IsDirectory() && hud->path == "ui/hud",
          "a folder with asset.json is a texture folder");
    Check(index.Find("ui/hud/fist.png") == nullptr,
          "a loose file inside another layer's texture folder is ignored");
    Check(FindAsset(index, "vehicles/newcar") != nullptr, "zip assets are indexed");
    Check(index.LooseFilesUnder("maps").size() == 1, "loose files are listed by prefix");
    std::string logical;
    Check(index.LogicalPathOf(glb ? glb->physical : L"", logical) &&
              logical == "vehicles/infernus.glb",
          "a physical path maps back to its logical path");
    auto zipLayers = layers;
    zipLayers.pop_back();
    vfs::FileIndex zipIndex;
    zipIndex.Build(zipLayers, notes);
    const auto* zippedFx = zipIndex.Find("data/effects.fxp");
    Check(zippedFx && zippedFx->layer == 1 && ReadFile(zippedFx->physical) == "zip FX",
          "a ZIP mod's native FX project overrides the base project");
}

void TestIndexCache() {
    const std::wstring root = TemporaryDirectory(L"cache");
    const std::wstring path = root + L"\\index.bin";
    vfs::IndexCache cache;
    cache.Load(path);
    Check(cache.Find(L"C:\\a", 10, 20, vfs::CacheKind::kManifest) == nullptr, "empty cache");
    cache.Store(L"C:\\a", 10, 20, vfs::CacheKind::kManifest, "payload");
    cache.Store(L"C:\\b", 1, 2, vfs::CacheKind::kGlbFacts, "3");
    Check(cache.Save(path), "cache saved");

    vfs::IndexCache loaded;
    loaded.Load(path);
    const std::string* hit = loaded.Find(L"C:\\a", 10, 20, vfs::CacheKind::kManifest);
    Check(hit && *hit == "payload", "a record survives a save and load");
    Check(loaded.Find(L"C:\\a", 11, 20, vfs::CacheKind::kManifest) == nullptr,
          "a size change misses");
    Check(loaded.Find(L"C:\\a", 10, 21, vfs::CacheKind::kManifest) == nullptr,
          "a write time change misses");
    Check(loaded.Save(path), "cache saved again");
    vfs::IndexCache pruned;
    pruned.Load(path);
    Check(pruned.Find(L"C:\\b", 1, 2, vfs::CacheKind::kGlbFacts) == nullptr,
          "records unused in a run are dropped on save");
}

// Vehicle upgrade parts name their vehicle's dictionary and come before it in
// asset order; the vehicle still owns the slot, so the dictionary is built
// from the vehicle's glb with the parts added.
void TestDictionaryOwner() {
    using registry::AssetType;
    using vfs::DictionaryUser;
    Check(vfs::SlotOwner({}) == nullptr, "a slot without served users has no owner");
    const std::vector<DictionaryUser> uranus = {
        {1092, AssetType::kObject}, {1088, AssetType::kObject}, {558, AssetType::kVehicle}};
    const DictionaryUser* owner = vfs::SlotOwner(uranus);
    Check(owner && owner->modelId == 558,
          "upgrade parts listed first leave the slot to the vehicle");
    const std::vector<DictionaryUser> objects = {{1500, AssetType::kObject},
                                                 {1501, AssetType::kTimedObject}};
    owner = vfs::SlotOwner(objects);
    Check(owner && owner->modelId == 1500, "an object dictionary belongs to its first user");
    const std::vector<DictionaryUser> ped = {{1600, AssetType::kObject}, {7, AssetType::kPed}};
    owner = vfs::SlotOwner(ped);
    Check(owner && owner->modelId == 7, "objects that name a ped's dictionary leave it to the ped");
    Check(vfs::OwnsDictionary(AssetType::kVehicle) && vfs::OwnsDictionary(AssetType::kPed) &&
              !vfs::OwnsDictionary(AssetType::kObject) &&
              !vfs::OwnsDictionary(AssetType::kWeapon),
          "vehicles and peds own their dictionaries, the other types share");
}

void TestNativeRequirements() {
    const std::wstring root = TemporaryDirectory(L"native-required");
    const std::wstring content = root + L"\\content";
    WriteFile(root + L"\\text\\american.gxt", "legacy must not satisfy content");
    for (const std::string& path : vfs::RequiredNativeFiles()) {
        if (path != "text/american.gxt") {
            WriteFile(content + L"\\" + std::wstring(path.begin(), path.end()), "native fixture");
        }
    }
    std::vector<std::string> notes;
    vfs::FileIndex files;
    files.Build({{"base", content}}, notes);
    Check(vfs::MissingNativeFiles(files) == std::vector<std::string>{"text/american.gxt"},
          "legacy GXT outside the layers never satisfies a required file");
    WriteFile(content + L"\\text\\american.gxt", "");
    files.Build({{"base", content}}, notes);
    Check(vfs::MissingNativeFiles(files) == std::vector<std::string>{"text/american.gxt"},
          "empty native files are rejected before native parsers run");
    WriteFile(content + L"\\text\\american.gxt", "complete language fixture");
    files.Build({{"base", content}}, notes);
    Check(vfs::MissingNativeFiles(files).empty(), "complete layered entry files pass startup check");
}

}  // namespace

void RunVfsTests() {
    std::printf("vfs\n");
    TestLogicalPaths();
    const auto dataPath = [](const char* path, const char* directory, const char* mode = "rb") {
        return vfs::NativeFilePath(path, directory, "D:/own game", mode);
    };
    Check(dataPath("DATA\\FONTS.DAT", "D:/own game/") == "data/fonts.dat",
          "native data paths normalize case and separators");
    Check(dataPath("HANDLING.CFG", "D:/own game/DATA/") == "data/handling.cfg",
          "relative reads use the logical directory even without a physical data folder");
    Check(dataPath("AMERICAN.GXT", "D:/own game/TEXT/") == "text/american.gxt" &&
              dataPath("text\\French.GXT", "D:/own game/") == "text/french.gxt",
          "GXT reads resolve relative and explicit language paths without a physical text folder");
    Check(dataPath("text/readme.txt", "D:/own game/").empty() &&
              dataPath("american.gxt", "D:/own game/TEXT/", "rb+").empty() &&
              dataPath("MPACK/MPACK1/TEXT.GXT", "C:/Users/player/Documents/").empty(),
          "only read-only GXT in the game text tree redirects; mission-pack user files stay separate");
    Check(dataPath("test.ped", "D:/own game/data/Decision/allowed/") ==
              "data/decision/allowed/test.ped", "nested native data preserves its logical path");
    Check(dataPath("D:/own game/data/script/main.scm", "C:/elsewhere/") ==
              "data/script/main.scm", "absolute own-game data paths resolve");
    Check(dataPath("fonts.dat", "D:/own game/data/", "r+").empty() &&
              dataPath("fonts.dat", "D:/own game/data/", "wb").empty(),
          "update and write modes never redirect to content");
    Check(dataPath("data/fonts.dat", "C:/Users/player/Documents/").empty() &&
              dataPath("D:/own game other/data/fonts.dat", "D:/own game/").empty() &&
              dataPath("../settings.dat", "D:/own game/data/").empty(),
          "user directories, sibling games and paths outside data are excluded");
    Check(!vfs::IsNativeDataFile("data/gta.dat") &&
              !vfs::IsNativeDataFile("data/maps/test.IPL") &&
              !vfs::IsNativeDataFile("data/script/script.img") &&
              !vfs::IsNativeDataFile("data/carmods.dat"),
          "native data does not reintroduce converted level/model/archive files");
    TestModOrder();
    TestZipExtraction();
    TestZipModRoots();
    TestFileIndex();
    TestIndexCache();
    TestDictionaryOwner();
    TestNativeRequirements();
}

}  // namespace tests
