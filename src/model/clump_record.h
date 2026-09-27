#pragma once

#include "core/byte_stream.h"
#include "game/rw_types.h"
#include "model/clump_builder.h"
#include "model/material_builder.h"
#include "model/mesh_data.h"

#include <cstdint>
#include <string>
#include <vector>

// Everything a loader hands RenderWare to build a clump, planned from the
// glb once: the frames, and per atomic the mesh, the materials and the
// plugin streams. The record is what a model's cooked file stores, so a
// streamed model is built with the same RenderWare calls from the same data
// without reading its glb again.
namespace model {

struct GeometryRecord {
    // The mesh without its glTF links (materials, joints and weights).
    MeshData mesh;
    std::vector<MaterialSpec> materials;
    // 2dfx and skin plugin streams in the DFF layout; empty for none.
    std::vector<uint8_t> effects;
    std::vector<uint8_t> skin;
};

struct AtomicRecord {
    int frame = 0;
    bool matFx = false;
    bool skinned = false;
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

// Creates the geometries, their plugin data and the clump. Texture names
// resolve through RwTextureRead, so the caller sets up the dictionaries.
game::RpClump* CreateClumpFromRecord(const ClumpRecord& record, std::string& error);

}  // namespace model
