#include "model/clump_record.h"

namespace model {
namespace {

// RpMeshHeader::numMeshes is 16-bit.
constexpr uint32_t kMaxParts = 0xFFFF;

void WriteFlag(core::ByteWriter& writer, bool value) {
    writer.Value(static_cast<uint8_t>(value ? 1 : 0));
}

bool ReadFlag(core::ByteReader& reader, bool& value) {
    uint8_t byte = 0;
    const bool ok = reader.Value(byte);
    value = byte != 0;
    return ok;
}

void WriteEnvMap(const EnvMapExtras& env, core::ByteWriter& writer) {
    WriteFlag(writer, env.present);
    writer.String(env.mode);
    writer.String(env.texture);
    writer.Value(env.coefficient);
    WriteFlag(writer, env.frameBufferAlpha);
    WriteFlag(writer, env.reflection);
    writer.Value(env.scale);
    writer.Value(env.transScale);
    writer.Value(env.shininess);
}

bool ReadEnvMap(core::ByteReader& reader, EnvMapExtras& env) {
    return ReadFlag(reader, env.present) && reader.String(env.mode) &&
           reader.String(env.texture) && reader.Value(env.coefficient) &&
           ReadFlag(reader, env.frameBufferAlpha) && ReadFlag(reader, env.reflection) &&
           reader.Value(env.scale) && reader.Value(env.transScale) && reader.Value(env.shininess);
}

void WritePbrTexture(const PbrTexture& texture, core::ByteWriter& writer) {
    writer.String(texture.name);
    writer.Value(static_cast<int32_t>(texture.texCoord));
}

bool ReadPbrTexture(core::ByteReader& reader, PbrTexture& texture) {
    int32_t texCoord = 0;
    const bool ok = reader.String(texture.name) && reader.Value(texCoord);
    texture.texCoord = texCoord;
    return ok;
}

void WritePbr(const PbrSpec& pbr, core::ByteWriter& writer) {
    WriteFlag(writer, pbr.present);
    writer.Value(static_cast<int32_t>(pbr.baseColorTexCoord));
    writer.Value(pbr.metallic);
    writer.Value(pbr.roughness);
    WritePbrTexture(pbr.metallicRoughness, writer);
    WritePbrTexture(pbr.normal, writer);
    writer.Value(pbr.normalScale);
    WritePbrTexture(pbr.occlusion, writer);
    writer.Value(pbr.occlusionStrength);
    WritePbrTexture(pbr.emissive, writer);
    writer.Value(pbr.emissiveFactor);
}

bool ReadPbr(core::ByteReader& reader, PbrSpec& pbr) {
    int32_t baseColorTexCoord = 0;
    const bool ok = ReadFlag(reader, pbr.present) && reader.Value(baseColorTexCoord) &&
                    reader.Value(pbr.metallic) && reader.Value(pbr.roughness) &&
                    ReadPbrTexture(reader, pbr.metallicRoughness) &&
                    ReadPbrTexture(reader, pbr.normal) && reader.Value(pbr.normalScale) &&
                    ReadPbrTexture(reader, pbr.occlusion) &&
                    reader.Value(pbr.occlusionStrength) &&
                    ReadPbrTexture(reader, pbr.emissive) && reader.Value(pbr.emissiveFactor);
    pbr.baseColorTexCoord = baseColorTexCoord;
    return ok;
}

void WriteMaterial(const MaterialSpec& spec, core::ByteWriter& writer) {
    writer.Value(spec.color);
    writer.String(spec.texture);
    writer.Value(spec.surface);
    WriteEnvMap(spec.envMap, writer);
    WriteFlag(writer, spec.reflection.present);
    writer.Value(spec.reflection.scale);
    writer.Value(spec.reflection.transScale);
    writer.Value(spec.reflection.shininess);
    writer.String(spec.envTexture);
    WriteFlag(writer, spec.specular.present);
    writer.Value(spec.specular.factor);
    writer.String(spec.specular.texture);
    WriteFlag(writer, spec.dualTexture.present);
    writer.String(spec.dualTexture.texture);
    writer.Value(spec.dualTexture.sourceBlend);
    writer.Value(spec.dualTexture.destinationBlend);
    WriteFlag(writer, spec.bumpMap.present);
    writer.Value(spec.bumpMap.coefficient);
    writer.String(spec.bumpMap.texture);
    writer.String(spec.bumpMap.bumpedTexture);
    WriteFlag(writer, spec.uvAnimations);
    WritePbr(spec.pbr, writer);
}

bool ReadMaterial(core::ByteReader& reader, MaterialSpec& spec) {
    return reader.Value(spec.color) && reader.String(spec.texture) &&
           reader.Value(spec.surface) && ReadEnvMap(reader, spec.envMap) &&
           ReadFlag(reader, spec.reflection.present) && reader.Value(spec.reflection.scale) &&
           reader.Value(spec.reflection.transScale) &&
           reader.Value(spec.reflection.shininess) && reader.String(spec.envTexture) &&
           ReadFlag(reader, spec.specular.present) && reader.Value(spec.specular.factor) &&
           reader.String(spec.specular.texture) && ReadFlag(reader, spec.dualTexture.present) &&
           reader.String(spec.dualTexture.texture) &&
           reader.Value(spec.dualTexture.sourceBlend) &&
           reader.Value(spec.dualTexture.destinationBlend) &&
           ReadFlag(reader, spec.bumpMap.present) && reader.Value(spec.bumpMap.coefficient) &&
           reader.String(spec.bumpMap.texture) && reader.String(spec.bumpMap.bumpedTexture) &&
           ReadFlag(reader, spec.uvAnimations) && ReadPbr(reader, spec.pbr);
}

void WriteMesh(const MeshData& mesh, core::ByteWriter& writer) {
    writer.Array(mesh.positions);
    writer.Array(mesh.normals);
    writer.Array(mesh.uv0);
    writer.Array(mesh.uv1);
    writer.Value(static_cast<uint32_t>(mesh.moreUvs.size()));
    for (const std::vector<float>& uvs : mesh.moreUvs) {
        writer.Array(uvs);
    }
    writer.Array(mesh.colors);
    writer.Array(mesh.nightColors);
    writer.Array(mesh.tangents);
    writer.Array(mesh.triangles);
    writer.Value(static_cast<uint32_t>(mesh.parts.size()));
    for (const MeshPart& part : mesh.parts) {
        writer.Value(part.material);
        WriteFlag(writer, part.strip);
        writer.Array(part.indices);
    }
    WriteFlag(writer, mesh.normalsWanted);
    WriteFlag(writer, mesh.lit);
}

bool ReadParts(core::ByteReader& reader, MeshData& mesh) {
    uint32_t parts = 0;
    if (!reader.Value(parts) || parts > kMaxParts) {
        return false;
    }
    mesh.parts.resize(parts);
    for (MeshPart& part : mesh.parts) {
        if (!reader.Value(part.material) || !ReadFlag(reader, part.strip) ||
            !reader.Array(part.indices)) {
            return false;
        }
    }
    return true;
}

bool ReadMoreUvs(core::ByteReader& reader, MeshData& mesh) {
    uint32_t sets = 0;
    if (!reader.Value(sets) || sets > kMaxMoreUvSets) {
        return false;
    }
    mesh.moreUvs.resize(sets);
    for (std::vector<float>& uvs : mesh.moreUvs) {
        if (!reader.Array(uvs)) {
            return false;
        }
    }
    return true;
}

bool ReadMesh(core::ByteReader& reader, MeshData& mesh) {
    return reader.Array(mesh.positions) && reader.Array(mesh.normals) &&
           reader.Array(mesh.uv0) && reader.Array(mesh.uv1) && ReadMoreUvs(reader, mesh) &&
           reader.Array(mesh.colors) &&
           reader.Array(mesh.nightColors) && reader.Array(mesh.tangents) &&
           reader.Array(mesh.triangles) && ReadParts(reader, mesh) &&
           ReadFlag(reader, mesh.normalsWanted) && ReadFlag(reader, mesh.lit);
}

void WriteAtomic(const AtomicRecord& atomic, core::ByteWriter& writer) {
    writer.Value(static_cast<int32_t>(atomic.frame));
    WriteFlag(writer, atomic.matFx);
    WriteFlag(writer, atomic.skinned);
    writer.Value(atomic.pipeline);
    WriteMesh(atomic.geometry.mesh, writer);
    writer.Value(static_cast<uint32_t>(atomic.geometry.materials.size()));
    for (const MaterialSpec& spec : atomic.geometry.materials) {
        WriteMaterial(spec, writer);
    }
    writer.Array(atomic.geometry.effects);
    writer.Array(atomic.geometry.skin);
    writer.Array(atomic.geometry.breakable);
    writer.Value(static_cast<uint32_t>(atomic.geometry.uvAnimations.size()));
    for (const UvAnimationSlots& slots : atomic.geometry.uvAnimations) {
        writer.Value(static_cast<uint32_t>(slots.size()));
        for (const UvAnimationSlot& slot : slots) {
            writer.Array(slot.stream);
            writer.String(slot.placeholder);
        }
    }
}

bool ReadAtomic(core::ByteReader& reader, AtomicRecord& atomic) {
    int32_t frame = 0;
    uint32_t materials = 0;
    if (!reader.Value(frame) || !ReadFlag(reader, atomic.matFx) ||
        !ReadFlag(reader, atomic.skinned) || !reader.Value(atomic.pipeline) ||
        !ReadMesh(reader, atomic.geometry.mesh) || !reader.Value(materials)) {
        return false;
    }
    atomic.frame = frame;
    atomic.geometry.materials.resize(materials);
    for (MaterialSpec& spec : atomic.geometry.materials) {
        if (!ReadMaterial(reader, spec)) {
            return false;
        }
    }
    uint32_t animated = 0;
    if (!reader.Array(atomic.geometry.effects) || !reader.Array(atomic.geometry.skin) ||
        !reader.Array(atomic.geometry.breakable) || !reader.Value(animated) ||
        animated > materials) {
        return false;
    }
    atomic.geometry.uvAnimations.resize(animated);
    for (UvAnimationSlots& slots : atomic.geometry.uvAnimations) {
        uint32_t count = 0;
        if (!reader.Value(count) || count > kUvAnimationSlots) {
            return false;
        }
        slots.resize(count);
        for (UvAnimationSlot& slot : slots) {
            if (!reader.Array(slot.stream) || !reader.String(slot.placeholder)) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace

void StripGltfLinks(MeshData& mesh) {
    mesh.materials.clear();
    mesh.joints.clear();
    mesh.weights.clear();
}

void WriteClumpRecord(const ClumpRecord& record, core::ByteWriter& writer) {
    writer.Value(static_cast<uint32_t>(record.frames.size()));
    for (const FrameSpec& frame : record.frames) {
        writer.String(frame.name);
        writer.Value(static_cast<int32_t>(frame.parent));
        writer.Value(frame.local);
        writer.Array(frame.hanim);
    }
    writer.Value(static_cast<uint32_t>(record.atomics.size()));
    for (const AtomicRecord& atomic : record.atomics) {
        WriteAtomic(atomic, writer);
    }
}

bool ReadClumpRecord(core::ByteReader& reader, ClumpRecord& record) {
    uint32_t frames = 0;
    if (!reader.Value(frames)) {
        return false;
    }
    record.frames.resize(frames);
    for (FrameSpec& frame : record.frames) {
        int32_t parent = 0;
        if (!reader.String(frame.name) || !reader.Value(parent) || !reader.Value(frame.local) ||
            !reader.Array(frame.hanim)) {
            return false;
        }
        frame.parent = parent;
    }
    uint32_t atomics = 0;
    if (!reader.Value(atomics)) {
        return false;
    }
    record.atomics.resize(atomics);
    for (AtomicRecord& atomic : record.atomics) {
        if (!ReadAtomic(reader, atomic)) {
            return false;
        }
    }
    return reader.Ok();
}

}  // namespace model
