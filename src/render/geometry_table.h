#pragma once

#include "game/rw_types.h"
#include "model/mesh_data.h"

#include <vector>

// Per-geometry tangents of normal-mapped PBR geometry, keyed by the
// RpGeometry pointer like the material table, and the Direct3D vertex buffer
// that feeds them to the shader as a second stream beside RenderWare's own.
namespace render {

// One tangent per geometry vertex, in the geometry's vertex order.
void AttachTangents(game::RpGeometry* geometry, std::vector<model::Tangent> tangents);

// The managed IDirect3DVertexBuffer9 of the geometry's tangents, created on
// first use (16 bytes per vertex); nullptr for geometry without tangents.
void* TangentBuffer(const game::RpGeometry* geometry);

// Queues the RpGeometryDestroy hook; live after core::ApplyQueuedHooks().
bool CreateGeometryHooks();

}  // namespace render
