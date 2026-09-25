#include "converter/formats/dff_structure.h"

#include "converter/formats/rw_chunk.h"
#include "converter/rw_ids.h"

#include <string>

namespace formats {

namespace {

// Frame List struct entry: 3x3 rotation, position, parent index, matrix flags.
constexpr size_t kFrameEntrySize = 56;
constexpr size_t kFrameFlagsSize = 4;
constexpr size_t kGeometryHeaderSize = 16;
// Clump struct: atomic count, then light and camera counts since RenderWare 3.3.
constexpr size_t kClumpStructShort = 4;
constexpr size_t kClumpStructLong = 12;

ParseStatus Within(const std::string& where, ParseStatus status) {
    if (!status.Ok()) {
        status.message = where + ": " + status.message;
    }
    return status;
}

ParseStatus Unexpected(uint32_t type, const char* parent) {
    return InvalidStatus("unexpected " + ChunkLabel(type) + " in " + parent);
}

// Reads the children of a container object, which start with its Struct.
ParseStatus ReadContainer(ByteSpan data, const char* what, std::vector<Chunk>& children) {
    ParseStatus status = ReadChunks(data, children);
    if (!status.Ok()) {
        return status;
    }
    if (children.empty() || children[0].type != kChunkStruct) {
        return InvalidStatus(std::string(what) + " does not start with a Struct");
    }
    return status;
}

ParseStatus ReadPlugins(ByteSpan extension, PluginList& plugins) {
    std::vector<Chunk> chunks;
    const ParseStatus status = ReadChunks(extension, chunks);
    for (const Chunk& chunk : chunks) {
        plugins.push_back(PluginChunk{chunk.type, chunk.data});
    }
    return status;
}

ParseStatus ReadFrameList(ByteSpan data, std::vector<DffFrame>& frames) {
    std::vector<Chunk> children;
    ParseStatus status = ReadContainer(data, "the frame list", children);
    if (!status.Ok()) {
        return status;
    }
    ByteReader reader(children[0].data);
    const uint32_t count = reader.U32();
    if (reader.HasItems(count, kFrameEntrySize)) {
        frames.resize(count);
        for (DffFrame& frame : frames) {
            for (float& value : frame.matrix) {
                value = reader.F32();
            }
            frame.parent = reader.I32();
            reader.Skip(kFrameFlagsSize);
        }
    }
    status = reader.Finish("the frame list struct");
    if (!status.Ok()) {
        return status;
    }
    if (children.size() - 1 != frames.size()) {
        return InvalidStatus(std::to_string(children.size() - 1) + " extensions for " +
                             std::to_string(frames.size()) + " frames");
    }
    for (size_t i = 0; i < frames.size() && status.Ok(); ++i) {
        const Chunk& child = children[i + 1];
        status = child.type == kChunkExtension ? ReadPlugins(child.data, frames[i].plugins)
                                               : Unexpected(child.type, "the frame list");
    }
    return status;
}

ParseStatus ReadMaterial(ByteSpan data, DffMaterial& material) {
    std::vector<Chunk> children;
    ParseStatus status = ReadContainer(data, "the material", children);
    for (size_t i = 1; i < children.size() && status.Ok(); ++i) {
        if (children[i].type == kChunkExtension) {
            status = ReadPlugins(children[i].data, material.plugins);
        } else if (children[i].type != kChunkTexture) {
            status = Unexpected(children[i].type, "a material");
        }
    }
    return status;
}

ParseStatus ReadMaterialList(ByteSpan data, DffGeometry& geometry) {
    std::vector<Chunk> children;
    ParseStatus status = ReadContainer(data, "the material list", children);
    if (!status.Ok()) {
        return status;
    }
    ByteReader reader(children[0].data);
    const uint32_t count = reader.U32();
    size_t stored = 0;
    if (reader.HasItems(count, 4)) {
        for (uint32_t i = 0; i < count; ++i) {
            const int32_t slot = reader.I32();
            if (slot >= static_cast<int32_t>(i) || slot < -1) {
                reader.Fail(ParseFailure::Invalid, "material slot " + std::to_string(i) +
                                                       " repeats slot " + std::to_string(slot));
            }
            stored += slot == -1 ? 1 : 0;
            geometry.materialSlots.push_back(slot);
        }
    }
    status = reader.Finish("the material list struct");
    if (status.Ok() && children.size() - 1 != stored) {
        status = InvalidStatus(std::to_string(children.size() - 1) + " materials for " +
                               std::to_string(stored) + " stored slots");
    }
    for (size_t i = 1; i < children.size() && status.Ok(); ++i) {
        if (children[i].type != kChunkMaterial) {
            return Unexpected(children[i].type, "the material list");
        }
        geometry.materials.emplace_back();
        status = Within("material " + std::to_string(i - 1),
                        ReadMaterial(children[i].data, geometry.materials.back()));
    }
    return status;
}

ParseStatus ReadGeometry(ByteSpan data, DffGeometry& geometry) {
    std::vector<Chunk> children;
    ParseStatus status = ReadContainer(data, "the geometry", children);
    if (!status.Ok()) {
        return status;
    }
    // Only the header is read; the rest of the struct is the geometry body.
    ByteReader reader(children[0].data);
    if (reader.Has(kGeometryHeaderSize)) {
        geometry.format = reader.U32();
        geometry.triangles = reader.U32();
        geometry.vertices = reader.U32();
        geometry.morphTargets = reader.U32();
    }
    status = reader.Status();
    for (size_t i = 1; i < children.size() && status.Ok(); ++i) {
        if (children[i].type == kChunkMaterialList) {
            status = ReadMaterialList(children[i].data, geometry);
        } else if (children[i].type == kChunkExtension) {
            status = ReadPlugins(children[i].data, geometry.plugins);
        } else {
            status = Unexpected(children[i].type, "a geometry");
        }
    }
    return status;
}

ParseStatus ReadGeometryList(ByteSpan data, std::vector<DffGeometry>& geometries) {
    std::vector<Chunk> children;
    ParseStatus status = ReadContainer(data, "the geometry list", children);
    if (!status.Ok()) {
        return status;
    }
    ByteReader reader(children[0].data);
    const uint32_t count = reader.U32();
    status = reader.Finish("the geometry list struct");
    if (status.Ok() && children.size() - 1 != count) {
        status = InvalidStatus(std::to_string(children.size() - 1) + " geometries for a count of " +
                               std::to_string(count));
    }
    for (size_t i = 1; i < children.size() && status.Ok(); ++i) {
        if (children[i].type != kChunkGeometry) {
            return Unexpected(children[i].type, "the geometry list");
        }
        geometries.emplace_back();
        status = Within("geometry " + std::to_string(i - 1),
                        ReadGeometry(children[i].data, geometries.back()));
    }
    return status;
}

ParseStatus ReadAtomic(ByteSpan data, DffAtomic& atomic) {
    std::vector<Chunk> children;
    ParseStatus status = ReadContainer(data, "the atomic", children);
    if (!status.Ok()) {
        return status;
    }
    ByteReader reader(children[0].data);
    atomic.frame = reader.I32();
    atomic.geometry = reader.I32();
    atomic.flags = reader.U32();
    reader.Skip(4);
    status = reader.Finish("the atomic struct");
    for (size_t i = 1; i < children.size() && status.Ok(); ++i) {
        if (children[i].type == kChunkExtension) {
            status = ReadPlugins(children[i].data, atomic.plugins);
        } else {
            status = Unexpected(children[i].type, "an atomic");
        }
    }
    return status;
}

ParseStatus ReadClumpStruct(ByteSpan data, uint32_t counts[3]) {
    if (data.size != kClumpStructShort && data.size != kClumpStructLong) {
        return InvalidStatus("clump struct of " + std::to_string(data.size) + " bytes");
    }
    ByteReader reader(data);
    for (size_t i = 0; i < data.size / 4; ++i) {
        counts[i] = reader.U32();
    }
    return reader.Finish("the clump struct");
}

ParseStatus ReadClumpChild(const Chunk& child, DffClump& clump) {
    switch (child.type) {
    case kChunkFrameList:
        return clump.frames.empty() ? ReadFrameList(child.data, clump.frames)
                                    : InvalidStatus("a second frame list");
    case kChunkGeometryList:
        return Within("geometry list", ReadGeometryList(child.data, clump.geometries));
    case kChunkAtomic:
        clump.atomics.emplace_back();
        return Within("atomic " + std::to_string(clump.atomics.size() - 1),
                      ReadAtomic(child.data, clump.atomics.back()));
    case kChunkLight:
        ++clump.lights;
        return ParseStatus{};
    case kChunkCamera:
        ++clump.cameras;
        return ParseStatus{};
    case kChunkStruct:
        // Each light and camera is preceded by a Struct holding its frame index.
        return ParseStatus{};
    case kChunkExtension:
        return ReadPlugins(child.data, clump.plugins);
    default:
        return Unexpected(child.type, "a clump");
    }
}

ParseStatus CheckClumpIndices(const DffClump& clump, const uint32_t counts[3]) {
    if (clump.atomics.size() != counts[0] || clump.lights != counts[1] ||
        clump.cameras != counts[2]) {
        return InvalidStatus("clump counts do not match its atomics, lights and cameras");
    }
    for (size_t i = 0; i < clump.atomics.size(); ++i) {
        const DffAtomic& atomic = clump.atomics[i];
        if (atomic.frame < 0 || static_cast<size_t>(atomic.frame) >= clump.frames.size() ||
            atomic.geometry < 0 ||
            static_cast<size_t>(atomic.geometry) >= clump.geometries.size()) {
            return InvalidStatus("atomic " + std::to_string(i) +
                                 " references a missing frame or geometry");
        }
    }
    return ParseStatus{};
}

ParseStatus ReadClump(ByteSpan data, DffClump& clump) {
    std::vector<Chunk> children;
    ParseStatus status = ReadContainer(data, "the clump", children);
    uint32_t counts[3] = {};
    if (status.Ok()) {
        status = ReadClumpStruct(children[0].data, counts);
    }
    for (size_t i = 1; i < children.size() && status.Ok(); ++i) {
        status = ReadClumpChild(children[i], clump);
    }
    return status.Ok() ? CheckClumpIndices(clump, counts) : status;
}

}

ParseStatus ReadDffFile(ByteSpan file, DffFile& dff) {
    std::vector<Chunk> chunks;
    ParseStatus status = ReadFileChunks(file, chunks);
    for (size_t i = 0; i < chunks.size() && status.Ok(); ++i) {
        const Chunk& chunk = chunks[i];
        if (chunk.type == kChunkUvAnimDictionary && i == 0) {
            dff.hasUvAnimations = true;
            dff.uvAnimations = chunk.data;
        } else if (chunk.type == kChunkClump) {
            dff.clumps.emplace_back();
            status = Within("clump " + std::to_string(dff.clumps.size() - 1),
                            ReadClump(chunk.data, dff.clumps.back()));
        } else {
            status = Unexpected(chunk.type, "the file");
        }
    }
    return status;
}

}
