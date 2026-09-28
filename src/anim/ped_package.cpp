#include "anim/ped_package.h"

#include "anim/anim_blocks.h"
#include "core/call_redirect.h"
#include "core/log.h"
#include "game/anim_addresses.h"
#include "game/rw_types.h"
#include "registry/content_scan.h"

#include <cstdint>

namespace anim {
namespace {

using StreamOpenFunction = game::RwStream*(__cdecl*)(int32_t, int32_t, const void*);

constexpr char kPedBlock[] = "ped";

// ANP3: tag, the size of what follows, the 24-character package name and
// the animation count (none).
struct StandInPackage {
    char tag[4];
    uint32_t size;
    char name[24];
    uint32_t animations;
};
static_assert(sizeof(StandInPackage) == 36);

const StandInPackage kStandIn = {{'A', 'N', 'P', '3'}, 28, "ped", 0};
game::RwMemory g_standIn = {reinterpret_cast<const uint8_t*>(&kStandIn), sizeof(kStandIn)};

StreamOpenFunction g_streamOpen = nullptr;

game::RwStream* __cdecl StreamOpenHook(int32_t type, int32_t access, const void* data) {
    if (registry::ActiveContent() && FindServedLibrary(kPedBlock)) {
        core::Log("anim: ped.ifp comes from the ped library");
        return g_streamOpen(game::kStreamMemory, game::kStreamRead, &g_standIn);
    }
    core::Log("anim: ERROR: the content serves no ped library; the game reads anim\\ped.ifp");
    return g_streamOpen(type, access, data);
}

}  // namespace

bool RedirectPedPackage() {
    if (!core::RedirectCall(game::kPedIfpStreamOpen, reinterpret_cast<void*>(&StreamOpenHook),
                            reinterpret_cast<void**>(&g_streamOpen))) {
        core::Log("anim: the game reads anim\\ped.ifp");
        return false;
    }
    return true;
}

}  // namespace anim
