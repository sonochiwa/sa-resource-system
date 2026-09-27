#pragma once

#include "game/render_types.h"

#include <cstddef>
#include <cstdint>

// Draws the PBR meshes of one atomic from RenderWare's instance data with
// the PBR shaders, then puts back the render state the stock pipelines
// expect: no shaders, nothing on the extra texture stages and streams.
namespace render {

struct MeshBatch {
    game::RpAtomic* atomic;
    game::RxD3D9ResEntryHeader* header;
    // Render callback flags (rpGEOMETRY*).
    uint32_t flags;
    // Vehicles and peds are lit by the world lights, buildings by prelight.
    bool dynamic;
    bool vehicle;
    // Skinned geometry: bone rows for registers c8 on (three per bone).
    const float* boneRows;
    uint32_t boneRegisters;
};

// False when the shaders or the vertex declaration are unavailable; nothing
// was drawn then, and the caller draws the meshes the stock way.
bool DrawPbrMeshes(const MeshBatch& batch, game::RxD3D9InstanceData* const* meshes,
                   size_t count);

// Atomics that reached a PBR pipeline, meshes drawn by DrawPbrMeshes and the
// time it took, since the last call; the Debug render test reports them.
struct RenderStats {
    uint64_t atomics = 0;
    uint64_t meshes = 0;
    double milliseconds = 0.0;
};
RenderStats TakeRenderStats();
// Counts an atomic that reached a PBR render callback.
void CountPbrAtomic();

}  // namespace render
