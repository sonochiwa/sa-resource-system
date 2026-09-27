#include "render/skin_draw.h"

#include "core/hook.h"
#include "core/log.h"
#include "game/render_addresses.h"
#include "game/render_api.h"
#include "render/material_table.h"
#include "render/mesh_draw.h"

#include <vector>

namespace render {
namespace {

// Bones the skinned PBR shader takes: registers c8 to c199, three per bone.
constexpr uint32_t kMaxBones = 64;
constexpr uint32_t kRegistersPerBone = 3;

using SetTypeFunction = game::RpAtomic*(__cdecl*)(game::RpAtomic*, int32_t);

struct Pending {
    game::RxD3D9InstanceData* mesh;
    const void* descriptor;
    const void* dispatch;
};

SetTypeFunction g_setType = nullptr;
game::RxPipeline* g_own = nullptr;
bool g_failed = false;
bool g_enabled = true;
// The atomic between the begin and end callbacks, whether its skin fits the
// shader, and the PBR meshes held back until its end.
game::RpAtomic* g_atomic = nullptr;
bool g_supported = false;
game::RxD3D9ResEntryHeader* g_header = nullptr;
std::vector<Pending> g_pending;

game::SkinNodeCallbacks& StockCallbacks() {
    return *static_cast<game::SkinNodeCallbacks*>(game::SkinPipeline()->nodes->privateData);
}

bool SkinFits(game::RpAtomic* atomic) {
    game::RpSkin* skin = atomic ? game::GeometrySkin(atomic->geometry) : nullptr;
    if (!skin || skin->numBones == 0 || skin->numBones > kMaxBones) {
        return false;
    }
    const auto* bytes = reinterpret_cast<const uint8_t*>(skin);
    return *reinterpret_cast<void* const*>(bytes + game::kSkinMeshBoneRleCount) == nullptr;
}

void __cdecl Begin(void* object, uint32_t type, void* descriptor) {
    CountPbrAtomic();
    g_atomic = static_cast<game::RpAtomic*>(object);
    g_supported = g_enabled && SkinFits(g_atomic);
    g_header = nullptr;
    g_pending.clear();
    reinterpret_cast<void(__cdecl*)(void*, uint32_t, void*)>(StockCallbacks().begin)(
        object, type, descriptor);
}

void __cdecl MeshRender(game::RxD3D9ResEntryHeader* header, game::RxD3D9InstanceData* mesh,
                        const void* descriptor, const void* dispatch) {
    if (g_supported && mesh->material->color.alpha != 0 && FindMaterial(mesh->material)) {
        g_header = header;
        g_pending.push_back({mesh, descriptor, dispatch});
        return;
    }
    StockCallbacks().meshRender(header, mesh, descriptor, dispatch);
}

void DrawPending() {
    alignas(16) static float bones[kMaxBones * kRegistersPerBone * 4];
    game::RpSkin* skin = game::GeometrySkin(g_atomic->geometry);
    game::SkinBoneMatrices(reinterpret_cast<game::RwMatrix*>(bones), g_atomic, skin);
    std::vector<game::RxD3D9InstanceData*> meshes;
    for (const Pending& pending : g_pending) {
        meshes.push_back(pending.mesh);
    }
    const MeshBatch batch = {g_atomic, g_header, g_atomic->geometry->flags, true, false,
                             bones, skin->numBones * kRegistersPerBone};
    if (DrawPbrMeshes(batch, meshes.data(), meshes.size())) {
        return;
    }
    for (const Pending& pending : g_pending) {
        StockCallbacks().meshRender(g_header, pending.mesh, pending.descriptor, pending.dispatch);
    }
}

void __cdecl End(void* object, uint32_t type, void* descriptor) {
    if (!g_pending.empty() && g_atomic == object) {
        DrawPending();
    }
    g_pending.clear();
    StockCallbacks().end(object, type, descriptor);
}

// A copy of the game's skin pipeline whose begin, mesh and end callbacks
// wrap the game's current ones.
game::RxPipeline* OwnPipeline() {
    if (g_own || g_failed) {
        return g_own;
    }
    game::RxPipeline* stock = game::SkinPipeline();
    game::RxPipeline* own =
        stock && stock->numNodes > 0 ? game::CreateAllInOnePipeline(true) : nullptr;
    if (!own || own->numNodes == 0) {
        g_failed = true;
        core::Log("PBR skin pipeline could not be created");
        return nullptr;
    }
    auto* callbacks = static_cast<game::SkinNodeCallbacks*>(own->nodes->privateData);
    *callbacks = StockCallbacks();
    callbacks->begin = reinterpret_cast<void*>(&Begin);
    callbacks->meshRender = &MeshRender;
    callbacks->end = &End;
    own->pluginId = stock->pluginId;
    own->pluginData = stock->pluginData;
    g_own = own;
    core::Log("PBR skin pipeline created");
    return own;
}

game::RpAtomic* __cdecl SetTypeHook(game::RpAtomic* atomic, int32_t type) {
    game::RpAtomic* result = g_setType(atomic, type);
    AdoptSkinnedAtomic(atomic);
    return result;
}

}  // namespace

bool CreateSkinHooks() {
    return core::CreateHook(game::kSkinAtomicSetType, reinterpret_cast<void*>(&SetTypeHook),
                            reinterpret_cast<void**>(&g_setType), true);
}

void AdoptSkinnedAtomic(game::RpAtomic* atomic) {
    if (!atomic || !game::SkinPipeline() || atomic->pipeline != game::SkinPipeline() ||
        !GeometryHasPbr(atomic->geometry)) {
        return;
    }
    game::RxPipeline* own = OwnPipeline();
    if (own) {
        atomic->pipeline = own;
    }
}

void SetSkinPbrEnabled(bool enabled) {
    g_enabled = enabled;
}

}  // namespace render
