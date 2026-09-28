#include "object/object_hooks.h"

#include "cook/cook_store.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/patch.h"
#include "game/addresses.h"
#include "game/object_api.h"
#include "game/rw_types.h"
#include "object/object_loader.h"
#include "vfs/content_index.h"
#include "vfs/virtual_image.h"

#include <cstdint>

namespace object {
namespace {

using LoadAtomicFileFn = bool(__cdecl*)(game::RwStream*, uint32_t);

LoadAtomicFileFn g_loadAtomicFile = nullptr;

// A glb that cannot be built falls back to the lower layers' copies, then to
// the model's IMG archive entry (format.md 2.3). The copy that failed is
// marked, so later starts begin at the next one, and the model cooks to the
// next copy's name.
bool __cdecl LoadAtomicFileHook(game::RwStream* stream, uint32_t modelId) {
    const auto id = static_cast<int32_t>(modelId);
    if (LoadAtomicModel(id, stream)) {
        return true;
    }
    if (!vfs::IsBound(id)) {
        return g_loadAtomicFile(stream, modelId);
    }
    for (cook::FailTarget(id); vfs::UseLowerLayer(id); cook::FailTarget(id)) {
        if (LoadAtomicModel(id, nullptr)) {
            return true;
        }
    }
    return vfs::LoadArchiveEntry(id, [modelId](game::RwStream* archive) {
        return g_loadAtomicFile(archive, modelId);
    });
}

}  // namespace

bool CreateObjectHooks() {
    const bool hookSite = core::VerifySite(game::kLoadAtomicFile);
    if (!game::VerifyObjectSites() || !hookSite) {
        core::Log("object hooks not installed: unexpected code");
        return false;
    }
    if (!core::CreateHook(game::kLoadAtomicFile, reinterpret_cast<void*>(&LoadAtomicFileHook),
                          reinterpret_cast<void**>(&g_loadAtomicFile))) {
        core::Log("object hooks not installed");
        return false;
    }
    return true;
}

}  // namespace object
