// The game loads every model from RenderWare DFF and TXD files inside IMG
// archives, and a mod can only replace those binary files whole. Resource
// System loads models from glTF 2.0 files in a content folder instead, each
// carrying its model's data on its root node, and turns them back into the
// RenderWare objects the engine expects, so the rest of the game runs
// unchanged.
//
// Content lives in a layered virtual file system: content, then every
// mod folder or zip under mods\, where a mod replaces a whole asset or adds
// a new one. The scan of the layers builds the asset registry: the data of
// each glb, read from its JSON chunk alone, becomes the IDE line the game's
// own loader parses, and a new asset gets a model ID that mods\ids.json
// keeps. When the game loads its
// level, default.dat and gta.dat come from the virtual file system and name
// its object type, map and collision files; the asset lines replace the
// IDE lines of the models they cover, and new models get their model infos
// in plugin memory. The game opens no IMG archive: where it would read their
// directories, the texture dictionaries, animation blocks and streamed files
// are registered from maps/streaming.json in the vanilla order, which saves
// depend on, and every resource the content provides is bound to a virtual
// image whose reads CdStreamRead sends to the resource's own file. A
// resource no layer's copy builds is logged and not loaded.
//
// Vehicles are built from their glb: when the streaming code converts a
// vehicle's TXD, the dictionary is built from the images of the asset's glb;
// when it converts the DFF, the clump is built from the glb with the game's
// own RenderWare functions: frames named after the roles in the node extras,
// geometry baked into the frames the engine expects, and paint and lamp
// materials marked with the stock magic colours. CVehicleModelInfo::SetClump
// then processes the clump exactly as it would a DFF.
//
// World objects and weapons follow the same pattern. A texture dictionary
// slot whose models all have assets is loaded from a TXD file written in
// memory from their glb images, so the game's own reader builds it. An objs
// or tobj model is read into a temporary clump whose atomics go to the model
// info through the game's SetRelatedModelInfoCB, as LoadAtomicFile does; anim
// and hier models and weapons get their frame tree and SetClump. 2dfx,
// breakable fragments, night colours, pipelines and UV animations are fed
// through the plugins' stream readers. Weapons and hier clumps keep the
// engine's shared collision models. New world objects, which no COL archive
// names, get extra COL slots whose archives are compiled from their glbs;
// the slots load once right after the game's own, so the IPL placements
// that follow make up their areas as for the vanilla archives.
//
// Vehicle upgrade parts are upgrade assets, loaded as world objects are.
// Where CVehicleModelInfo::LoadVehicleUpgrades would read carmods.dat, the
// tables it fills (each part's slot, the parts each vehicle takes, the wheel
// sets, the linked pairs) are written from the registry, which built them
// from the parts and the vehicles' upgrades lists. The mod garages still
// read shopping.dat; once CShopping has loaded the car mod prices or a
// garage's items, the parts' prices, names and garages come from their
// assets, and a new part's name comes from a text key of its own.
//
// Peds load the same way. Their joints carry the stock bone IDs; the loader
// sorts them into the HAnim order of male01, which the engine's static
// animation groups are bound to, creates the frames in the vanilla frame
// order, and feeds the bone IDs, the hierarchy's node table and the skin
// (weights, bone indices, inverse bind matrices) through the HAnim and skin
// plugins' own stream readers, so CPedModelInfo::SetClump receives the
// objects a ped DFF would give.
//
// Models the game loads by name (special characters, cutscene models) are
// peds or clumps marked loadedByName. Each gets the extra-objects directory
// entry of its name and a texture
// dictionary slot of its name, both bound to its glb, so
// CStreaming::RequestSpecialModel binds it to a special or cutscene slot as
// it would a DFF of cutscene.img; the level file then drops that archive.
// The cutscene manager's reads of anim\cuts.img are redirected to the
// cutscene's .cut and .dat files and its animation library.
//
// A few files the game reads by path before or outside the streaming code
// come from the content as well: the grass models of CPlantMgr are built
// from glb files, ped.ifp from the ped library, the version text the game
// reads from models\coll\peds.col is set directly, and the CdStreamInit
// probe reads the plugin's own file instead of models\gta3.img. The game
// waits in that probe until the initialization thread has installed every
// hook, so all of them are live before RenderWare starts.
//
// Clothes items are glb files with a skinned mesh per body shape (normal,
// fat, ripped), their textures PNG files. The clothes builder finds both by
// name key in its player.img directory, which stays empty, and requests the
// position it finds; the lookup answers with a file of the virtual image,
// and the streamed clump is built with the three atomics, in vanilla vertex
// order, that the builder blends by the player's fat and muscle stats.
//
// Animation libraries are glb files with one glTF animation per clip.
// Streamed animation blocks read their library through the virtual image,
// ped.ifp and cutscene IFPs are swapped for their library when they load;
// either way the library is written out as the IFP package the game's own
// loader reads, with the converter's axis and time changes undone, so the
// game builds the same hierarchies it builds from the IFP.
//
// The model-less texture dictionaries (fonts, HUD, menus, loading screens,
// radar tiles, particles, effects, grass, script sprites) are PNG folders
// with a textureSet manifest naming the vanilla TXD. When the game loads such
// a TXD by path, or streams a radar tile, the dictionary is built from the
// folder of the highest layer instead. The fonts and the HUD load while
// RenderWare starts, so these hooks go live with the others and the folder
// scan runs before the registry scan.

#include "anim/load_hook.h"
#include "anim/ped_package.h"
#include "autotest/audit_tour.h"
#include "autotest/autotest.h"
#include "autotest/content_test.h"
#include "autotest/crash_capture.h"
#include "autotest/file_audit.h"
#include "autotest/interactive_test.h"
#include "autotest/object_role_test.h"
#include "autotest/plain_file_test.h"
#include "autotest/profile_test.h"
#include "autotest/render_test.h"
#include "autotest/weapon_role_test.h"
#include "clothes/clothes_loader.h"
#include "collision/new_objects.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/module.h"
#include "cutscene/cutscene_files.h"
#include "cutscene/named_models.h"
#include "game/addresses.h"
#include "game/executable_check.h"
#include "game/loader_addresses.h"
#include "limits/handling_table.h"
#include "limits/kill_counter.h"
#include "limits/model_infos.h"
#include "limits/new_handling.h"
#include "limits/vehicle_tables.h"
#include "native/native_store.h"
#include "object/object_hooks.h"
#include "object/plant_models.h"
#include "registry/content_scan.h"
#include "registry/level_hooks.h"
#include "registry/model_feed.h"
#include "render/pipelines.h"
#include "streaming/request_guard.h"
#include "streaming/streaming_hooks.h"
#include "ui/dictionary_hooks.h"
#include "ui/texture_sets.h"
#include "vehicle/parent_behaviour.h"
#include "vehicle/upgrade_hooks.h"
#include "vfs/effects_file.h"
#include "vfs/native_data.h"
#include "vfs/stream_probe.h"
#include "vfs/streaming_binding.h"
#include "vfs/version_stamp.h"

#include <windows.h>

#include <string>

namespace {

// Debug builds only: set to 1 to leave vanilla loading in place, so the
// autotest dumps the DFF models for comparison.
constexpr wchar_t kVanillaSwitch[] = L"RESOURCESYSTEM_VANILLA";
// Debug builds only: a log file name used instead of the default one, for a
// run beside a game process that still holds the default log open.
constexpr wchar_t kLogNameVariable[] = L"RESOURCESYSTEM_LOG";

std::wstring LogName(bool vanilla) {
    if constexpr (core::kDebugBuild) {
        wchar_t name[MAX_PATH] = {};
        const DWORD length = GetEnvironmentVariableW(kLogNameVariable, name, MAX_PATH);
        if (length != 0 && length < MAX_PATH) {
            return name;
        }
    }
    return vanilla ? L"ResourceSystem.vanilla.log" : L"ResourceSystem.log";
}

// Runs once every model info exists, before any vehicle is created: the
// vehicle tables, handling records and parent behaviour new vehicles need.
void PrepareNewModels(const registry::Content& content) {
    limits::ExtendVehicleTables(content);
    limits::AssignNewHandling(content);
    vehicle::AdoptParentBehaviour(content);
}

// Asset types the object loader builds; their TXDs go through the TXD hooks
// of the streaming hooks, so they are served only with those.
constexpr registry::AssetType kObjectTypes[] = {
    registry::AssetType::kObject, registry::AssetType::kTimedObject,
    registry::AssetType::kAnimatedObject, registry::AssetType::kClump,
    registry::AssetType::kWeapon, registry::AssetType::kUpgrade};

// The level hooks must be live before CGame::Initialise (game state 8) runs
// LoadLevel. The game waits in CdStreamInit until every hook is installed
// (vfs/stream_probe.h); only a loader that runs the plugin after the game
// has started arrives too late. streamed is set when the virtual image
// serves streaming resources.
bool CreateContentHooks(bool& streamed) {
    const int32_t state = *reinterpret_cast<const int32_t*>(game::kGameState);
    if (state >= game::kGameStateLoadingStarted) {
        core::Log("game state %d: the level is already loading; content loading is inactive",
                  state);
        return false;
    }
    const bool ownedModels = limits::CreateModelInfoHooks();
    if (!registry::CreateLevelHooks()) {
        return ownedModels;
    }
    registry::CreateModelFeedHooks(&limits::ClaimModelInfo, &PrepareNewModels);
    streamed = vfs::CreateStreamingHooks() && streaming::CreateRequestGuardHook();
    if (streamed) {
        collision::CreateNewObjectHook();
    }
    limits::CreateKillCounterPatches();
    limits::CreateHandlingHooks();
    vehicle::CreateParentBehaviourHooks();
    return true;
}

// The hooks that serve the content; true when any was queued.
bool CreateServingHooks() {
    bool streamed = false;
    bool queued = CreateContentHooks(streamed);
    queued = ui::CreateDictionaryHooks() || queued;
    queued = vfs::CreateVersionHook() || queued;
    object::RedirectPlantModels();
    anim::RedirectPedPackage();
    if (streaming::CreateStreamingHooks()) {
        registry::SetServed(registry::AssetType::kVehicle);
        registry::SetServed(registry::AssetType::kPed);
        if (streamed) {
            registry::SetNamedModelsServed();
        }
        if (clothes::CreateClothesHooks()) {
            registry::SetServed(registry::AssetType::kClothing);
        }
        queued = true;
        if (object::CreateObjectHooks()) {
            for (const registry::AssetType type : kObjectTypes) {
                registry::SetServed(type);
            }
            vehicle::CreateUpgradeHooks();
        }
    }
    queued = render::CreateRenderHooks() || queued;
    cutscene::CreateCutsceneFileHooks();
    return queued;
}

// Verifies the executable and installs every hook; false when the plugin
// stays inactive.
bool InstallHooks(bool vanilla) {
    if (!game::VerifyExecutable() || !core::InitializeHooks()) {
        return false;
    }
    if constexpr (core::kDebugBuild) {
        // Explicit diagnostic capture covers every test entry point and
        // content initialization; failure is already logged, not recovered.
        autotest::PrepareCrashCapture();
        // Live at once, so the audit sees as much of the start-up as it can.
        if (autotest::CreateFileAuditHooks()) {
            if (!core::ApplyQueuedHooks()) {
                return false;
            }
        }
    }
    bool queued = false;
    if (vanilla) {
        core::Log("%ls is set: models load from the IMG archives", kVanillaSwitch);
    } else {
        queued = CreateServingHooks();
    }
    // Without content (the vanilla pass) the hooks only report each block
    // that loads, for the autotest.
    queued = anim::CreateAnimationHooks(!vanilla) || queued;
    if constexpr (core::kDebugBuild) {
        queued = autotest::CreatePlainFileTestHooks() || autotest::CreateWeaponRoleTestHooks() ||
                 autotest::CreateObjectRoleTestHooks() ||
                 autotest::CreateInteractiveTestHooks() || autotest::CreateAuditTourHooks() ||
                 autotest::CreateContentTestHooks() ||
                 autotest::CreateAutotestHooks() || autotest::CreateRenderTestHooks() ||
                 autotest::CreateProfileTestHooks() || queued;
    }
    return !queued || core::ApplyQueuedHooks();
}

DWORD WINAPI Initialize(LPVOID) {
    const bool vanilla = core::kDebugBuild && core::EnvironmentFlag(kVanillaSwitch);
    core::OpenLog(LogName(vanilla).c_str());
    vfs::LogStreamProbe();
    const bool active = InstallHooks(vanilla);
    if (active && !vanilla) {
        vfs::RedirectEffectsProject();
        vfs::InstallNativeDataHook();
    }
    // The game's main thread waits in CdStreamInit until here.
    vfs::ReleaseStreamProbe();
    if (active && !vanilla) {
        native::OpenStore(core::GameDirectory() + L"\\cache");
        ui::ScanTextureSets(core::GameDirectory());
        registry::ScanContent(core::GameDirectory());
    }
    return 0;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        core::SetSelfModule(instance);
        DisableThreadLibraryCalls(instance);
        const HANDLE thread = CreateThread(nullptr, 0, Initialize, nullptr, 0, nullptr);
        if (thread) {
            // The one patch made under the loader lock: the main thread
            // reaches CdStreamInit before a busy machine runs the
            // initialization thread, and a probe of the missing archive hangs
            // the game. The redirected probe waits for that thread, so it is
            // made only when the thread exists.
            vfs::RedirectStreamProbe();
            CloseHandle(thread);
        }
    }
    return TRUE;
}
