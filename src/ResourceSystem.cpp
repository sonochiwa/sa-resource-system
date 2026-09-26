// The game loads every model from RenderWare DFF and TXD files inside IMG
// archives, and a mod can only replace those binary files whole. Resource
// System loads models from glTF 2.0 files and JSON manifests in a content
// folder instead, and turns them back into the RenderWare objects the engine
// expects, so the rest of the game runs unchanged.
//
// This stage covers vehicles of the automobile class. When the streaming code
// converts a vehicle's TXD, the dictionary is built from the images of the
// asset's glb; when it converts the DFF, the clump is built from the glb with
// the game's own RenderWare functions: frames named after the roles in the
// node extras, geometry baked into the frames the engine expects, and paint
// and lamp materials marked with the stock magic colours. Only the collision
// chunk of the DFF is still read. CVehicleModelInfo::SetClump then processes
// the clump exactly as it would a DFF.
//
// World objects and weapons follow the same pattern. A texture dictionary
// slot whose models all have assets is loaded from a TXD file written in
// memory from their glb images, so the game's own reader builds it. An objs
// or tobj model is read into a temporary clump whose atomics go to the model
// info through the game's SetRelatedModelInfoCB, as LoadAtomicFile does; anim
// and hier models and weapons get their frame tree and SetClump. 2dfx,
// breakable fragments, night colours, pipelines and UV animations are fed
// through the plugins' stream readers. Collision still comes from the COL
// archives and the engine's shared weapon and bounding-box models.

#include "autotest/autotest.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/module.h"
#include "game/executable_check.h"
#include "object/object_hooks.h"
#include "vehicle/streaming_hooks.h"
#include "vfs/content_index.h"
#include "vfs/object_index.h"

#include <windows.h>

namespace {

// Debug builds only: set to 1 to leave vanilla loading in place, so the
// autotest dumps the DFF models for comparison.
constexpr wchar_t kVanillaSwitch[] = L"RESOURCESYSTEM_VANILLA";

DWORD WINAPI Initialize(LPVOID) {
    const bool vanilla = core::kDebugBuild && core::EnvironmentFlag(kVanillaSwitch);
    core::OpenLog(vanilla ? L"ResourceSystem.vanilla.log" : L"ResourceSystem.log");
    if (!game::VerifyExecutable() || !core::InitializeHooks()) {
        return 0;
    }

    bool queued = false;
    if (vanilla) {
        core::Log("%ls is set: models load from the IMG archives", kVanillaSwitch);
    } else {
        vfs::ScanBaseContent(core::GameDirectory());
        queued = vehicle::CreateStreamingHooks();
        if (object::CreateObjectHooks()) {
            vfs::ScanObjectContent(core::GameDirectory());
            queued = true;
        }
    }
    if constexpr (core::kDebugBuild) {
        queued = autotest::CreateAutotestHooks() || queued;
    }
    if (queued) {
        core::ApplyQueuedHooks();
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
            CloseHandle(thread);
        }
    }
    return TRUE;
}
