#include "render/pipelines.h"

#include "core/hook.h"
#include "core/log.h"
#include "core/patch.h"
#include "game/render_addresses.h"
#include "game/render_api.h"
#include "render/geometry_table.h"
#include "render/material_table.h"
#include "render/mesh_draw.h"
#include "render/skin_draw.h"

#include <cstring>
#include <vector>

namespace render {
namespace {

enum Kind { kVehicle, kBuilding, kNight, kKindCount };

using SetupFunction = game::RpAtomic*(__cdecl*)(game::RpAtomic*);
using StockPipeline = game::RxPipeline* (*)();

struct Slot {
    const char* name;
    StockPipeline stock;
    game::RxPipeline* own;
    bool failed;
};

Slot g_slots[kKindCount] = {
    {"vehicle", &game::CarPipeline, nullptr, false},
    {"building", &game::BuildingPipeline, nullptr, false},
    {"night building", &game::NightPipeline, nullptr, false},
};
SetupFunction g_setups[kKindCount] = {};
bool g_enabled = true;
// A filtered copy of a resource entry: the header and the stock meshes.
std::vector<uint8_t> g_filtered;

game::RxPipelineNode* NodeOf(game::RxPipeline* pipeline) {
    return pipeline && pipeline->numNodes > 0 ? pipeline->nodes : nullptr;
}

// RwRaster format >> 8 of the pixel formats with alpha: 1555, 4444, 8888.
bool RasterHasAlpha(const game::RwTexture* texture) {
    const uint8_t format = texture && texture->raster ? texture->raster->format & 0x0F : 0;
    return format == 0x01 || format == 0x03 || format == 0x05;
}

bool Blended(const game::RxD3D9InstanceData& mesh) {
    const game::RpMaterial* material = mesh.material;
    return mesh.vertexAlpha != 0 || material->color.alpha != 255 ||
           RasterHasAlpha(material->texture);
}

// Calls the game pipeline's render callback with only the meshes listed.
void RenderStock(game::RenderCallback stock, game::RwResEntry* entry, void* object, uint8_t type,
                 uint32_t flags, game::RxD3D9InstanceData* const* meshes, size_t count) {
    const size_t head = sizeof(game::RwResEntry) + sizeof(game::RxD3D9ResEntryHeader);
    g_filtered.resize(head + count * sizeof(game::RxD3D9InstanceData));
    std::memcpy(g_filtered.data(), entry, head);
    auto* header = reinterpret_cast<game::RxD3D9ResEntryHeader*>(g_filtered.data() +
                                                                 sizeof(game::RwResEntry));
    header->numMeshes = static_cast<uint32_t>(count);
    for (size_t i = 0; i < count; ++i) {
        std::memcpy(g_filtered.data() + head + i * sizeof(game::RxD3D9InstanceData), meshes[i],
                    sizeof(game::RxD3D9InstanceData));
    }
    stock(reinterpret_cast<game::RwResEntry*>(g_filtered.data()), object, type, flags);
}

// Opaque PBR meshes first, then the stock meshes in their order, then the
// blended PBR meshes over both.
void Render(Kind kind, game::RwResEntry* entry, void* object, uint8_t type, uint32_t flags) {
    CountPbrAtomic();
    const game::RenderCallback stock =
        game::GetRenderCallBack(NodeOf(g_slots[kind].stock()));
    // Shadow and silhouette passes (SilentPatch's shadow camera) render
    // untextured; they stay with the game.
    const uint32_t textured = game::kRenderTextured | game::kRenderTextured2;
    if (!g_enabled || type != game::kObjectAtomic || (flags & textured) == 0) {
        stock(entry, object, type, flags);
        return;
    }
    auto* header = reinterpret_cast<game::RxD3D9ResEntryHeader*>(entry + 1);
    auto* meshes = reinterpret_cast<game::RxD3D9InstanceData*>(header + 1);
    static std::vector<game::RxD3D9InstanceData*> opaque;
    static std::vector<game::RxD3D9InstanceData*> blended;
    static std::vector<game::RxD3D9InstanceData*> others;
    opaque.clear();
    blended.clear();
    others.clear();
    for (uint32_t i = 0; i < header->numMeshes; ++i) {
        game::RxD3D9InstanceData* mesh = &meshes[i];
        if (!FindMaterial(mesh->material)) {
            others.push_back(mesh);
        } else if (mesh->material->color.alpha != 0) {
            (Blended(*mesh) ? blended : opaque).push_back(mesh);
        }
    }
    if (opaque.empty() && blended.empty()) {
        stock(entry, object, type, flags);
        return;
    }
    auto* atomic = static_cast<game::RpAtomic*>(object);
    const bool vehicle = kind == kVehicle;
    const MeshBatch batch = {atomic, header, flags, vehicle, vehicle, nullptr, 0};
    if (!DrawPbrMeshes(batch, opaque.data(), opaque.size())) {
        stock(entry, object, type, flags);
        return;
    }
    if (!others.empty()) {
        RenderStock(stock, entry, object, type, flags, others.data(), others.size());
    }
    if (!DrawPbrMeshes(batch, blended.data(), blended.size())) {
        RenderStock(stock, entry, object, type, flags, blended.data(), blended.size());
    }
}

void __cdecl RenderVehicle(game::RwResEntry* entry, void* object, uint8_t type, uint32_t flags) {
    Render(kVehicle, entry, object, type, flags);
}

void __cdecl RenderBuilding(game::RwResEntry* entry, void* object, uint8_t type, uint32_t flags) {
    Render(kBuilding, entry, object, type, flags);
}

void __cdecl RenderNight(game::RwResEntry* entry, void* object, uint8_t type, uint32_t flags) {
    Render(kNight, entry, object, type, flags);
}

constexpr game::RenderCallback kRenderCallbacks[kKindCount] = {&RenderVehicle, &RenderBuilding,
                                                               &RenderNight};

// A copy of the game's pipeline of that kind with its instancing callbacks
// and the PBR render callback; created on first use.
game::RxPipeline* OwnPipeline(Kind kind) {
    Slot& slot = g_slots[kind];
    if (slot.own || slot.failed) {
        return slot.own;
    }
    game::RxPipeline* stock = slot.stock();
    game::RxPipelineNode* stockNode = NodeOf(stock);
    game::RxPipeline* own = stockNode ? game::CreateAllInOnePipeline(false) : nullptr;
    game::RxPipelineNode* node = NodeOf(own);
    if (!node) {
        slot.failed = true;
        core::Log("PBR %s pipeline could not be created", slot.name);
        return nullptr;
    }
    game::SetInstanceCallBack(node, game::GetInstanceCallBack(stockNode));
    game::SetReinstanceCallBack(node, game::GetReinstanceCallBack(stockNode));
    game::SetLightingCallBack(node, game::GetLightingCallBack(stockNode));
    game::SetRenderCallBack(node, kRenderCallbacks[kind]);
    own->pluginId = stock->pluginId;
    own->pluginData = stock->pluginData;
    slot.own = own;
    core::Log("PBR %s pipeline created", slot.name);
    return own;
}

// Runs after the game's setup gave the atomic the pipeline of `kind`.
void Adopt(game::RpAtomic* atomic, Kind kind) {
    if (!atomic || atomic->pipeline != g_slots[kind].stock() ||
        !GeometryHasPbr(atomic->geometry)) {
        return;
    }
    game::RxPipeline* own = OwnPipeline(kind);
    if (own) {
        atomic->pipeline = own;
    }
}

template <Kind kind>
game::RpAtomic* __cdecl SetupHook(game::RpAtomic* atomic) {
    game::RpAtomic* result = g_setups[kind](atomic);
    Adopt(atomic, kind);
    return result;
}

void CreateSetupHooks() {
    const core::CodeSite* sites[kKindCount] = {&game::kCarAtomicSetup,
                                               &game::kBuildingAtomicSetup,
                                               &game::kNightAtomicSetup};
    void* detours[kKindCount] = {reinterpret_cast<void*>(&SetupHook<kVehicle>),
                                 reinterpret_cast<void*>(&SetupHook<kBuilding>),
                                 reinterpret_cast<void*>(&SetupHook<kNight>)};
    for (int kind = 0; kind < kKindCount; ++kind) {
        if (!core::CreateHook(*sites[kind], detours[kind],
                              reinterpret_cast<void**>(&g_setups[kind]), true)) {
            core::Log("PBR %s atomics stay on the stock pipeline", g_slots[kind].name);
        }
    }
}

}  // namespace

bool CreateRenderHooks() {
    if (!game::VerifyRenderFunctions()) {
        core::Log("PBR rendering is off: unexpected code in the render functions");
        return false;
    }
    if (!CreateMaterialHooks()) {
        core::Log("PBR rendering is off: RpMaterialDestroy cannot be hooked");
        return false;
    }
    CreateGeometryHooks();
    CreateSetupHooks();
    if (!CreateSkinHooks()) {
        core::Log("PBR skinned atomics stay on the stock pipeline");
    }
    return true;
}

void SetPbrEnabled(bool enabled) {
    g_enabled = enabled;
    SetSkinPbrEnabled(enabled);
}

bool PbrEnabled() {
    return g_enabled;
}

}  // namespace render
