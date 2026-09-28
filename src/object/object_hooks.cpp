#include "object/object_hooks.h"

#include "core/hook.h"
#include "core/log.h"
#include "core/patch.h"
#include "game/addresses.h"
#include "game/object_api.h"
#include "game/rw_types.h"
#include "object/object_loader.h"

#include <cstdint>

namespace object {
namespace {

using LoadAtomicFileFn = bool(__cdecl*)(game::RwStream*, uint32_t);

LoadAtomicFileFn g_loadAtomicFile = nullptr;

bool __cdecl LoadAtomicFileHook(game::RwStream* stream, uint32_t modelId) {
    if (LoadAtomicModel(static_cast<int32_t>(modelId), stream)) {
        return true;
    }
    return g_loadAtomicFile(stream, modelId);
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
