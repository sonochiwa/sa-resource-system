#pragma once

#include "core/byte_stream.h"
#include "model/clump_builder.h"
#include "model/material_builder.h"
#include "model/uv_animations.h"
#include "model/mesh_data.h"

#include <cstdint>
#include <string>
#include <vector>

// Everything a loader hands RenderWare to build a clump, planned from the
// glb once: the frames, and per atomic the mesh, the materials and the
// plugin streams. The record is what a model's native file stores, so a
// streamed model is built with the same RenderWare calls from the same data
// without reading its glb again. Every field of MeshData, MaterialSpec and
// FrameSpec that CreateGeometry, CreateMaterial or CreateClump reads must be
// written here (clump_record.cpp); the vehicle autotest's run from native
// files shows a missing one.
namespace model {

struct GeometryRecord {
    // The mesh without its glTF links (materials, joints and weights).
    MeshData mesh;
    std::vector<MaterialSpec> materials;
    // 2dfx, skin and Breakable plugin streams in the DFF layout; empty for
    // none.
    std::vector<uint8_t> effects;
    std::vector<uint8_t> skin;
    std::vector<uint8_t> breakable;
    // The UV animations of each material in order, up to the last animated
    // one; empty when no material has any.
    std::vector<UvAnimationSlots> uvAnimations;
};

struct AtomicRecord {
    int frame = 0;
    bool matFx = false;
    bool skinned = false;
    // Pipeline Set plugin ID; 0 writes none (clump_builder.h).
    uint32_t pipeline = 0;
    GeometryRecord geometry;
};

struct ClumpRecord {
    std::vector<FrameSpec> frames;
    std::vector<AtomicRecord> atomics;
};

// Drops what the record does not keep from a planned mesh.
void StripGltfLinks(MeshData& mesh);

void WriteClumpRecord(const ClumpRecord& record, core::ByteWriter& writer);
bool ReadClumpRecord(core::ByteReader& reader, ClumpRecord& record);

}  // namespace model
