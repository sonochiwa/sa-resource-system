#include "record_tests.h"

#include "test_support.h"

#include "core/byte_stream.h"
#include "model/clump_record.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace tests {
namespace {

model::MaterialSpec PbrMaterial() {
    model::MaterialSpec spec;
    spec.color = {10, 20, 30, 200};
    spec.texture = "body";
    spec.surface = {0.5f, 0.25f, 0.75f};
    spec.envMap.present = true;
    spec.envMap.mode = "wave";
    spec.envMap.texture = "vehicleenvmap128";
    spec.envMap.coefficient = 0.6f;
    spec.envMap.frameBufferAlpha = true;
    spec.envMap.reflection = true;
    spec.envMap.scale[0] = 2.0f;
    spec.envMap.transScale[1] = 3.0f;
    spec.envMap.shininess = 0.4f;
    spec.reflection.present = true;
    spec.reflection.scale[1] = 1.5f;
    spec.reflection.shininess = 0.2f;
    spec.envTexture = "vehicleenvmap128";
    spec.specular.present = true;
    spec.specular.factor = 0.9f;
    spec.specular.texture = "spec";
    spec.pbr.present = true;
    spec.pbr.baseColorTexCoord = 1;
    spec.pbr.metallic = 0.3f;
    spec.pbr.roughness = 0.7f;
    spec.pbr.metallicRoughness = {"body_mr", 0};
    spec.pbr.normal = {"body_n", 1};
    spec.pbr.normalScale = 0.8f;
    spec.pbr.occlusion = {"body_ao", 0};
    spec.pbr.occlusionStrength = 0.5f;
    spec.pbr.emissive = {"body_e", 1};
    spec.pbr.emissiveFactor[0] = 1.0f;
    spec.pbr.emissiveFactor[2] = 0.25f;
    return spec;
}

model::ClumpRecord SampleRecord() {
    model::ClumpRecord record;
    model::FrameSpec root = {"root", -1, model::Identity(), {}};
    model::FrameSpec child = {"chassis", 0, model::Identity(), {1, 2, 3}};
    child.local.m[12] = 4.0f;
    record.frames = {root, child};
    model::AtomicRecord atomic;
    atomic.frame = 1;
    atomic.matFx = true;
    atomic.skinned = true;
    atomic.pipeline = 7;
    model::MeshData& mesh = atomic.geometry.mesh;
    mesh.positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    mesh.normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
    mesh.uv0 = {0, 0, 1, 0, 0, 1};
    mesh.uv1 = {0.5f, 0.5f, 1, 0.5f, 0.5f, 1};
    mesh.colors = {{1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12}};
    mesh.nightColors = mesh.colors;
    mesh.tangents = {{1, 0, 0, 1}, {1, 0, 0, -1}, {0, 1, 0, 1}};
    mesh.triangles = {{{0, 1, 2}, 0}};
    mesh.parts = {{1, true, {0, 1, 2, 2}}};
    mesh.normalsWanted = false;
    mesh.lit = false;
    atomic.geometry.materials = {PbrMaterial(), model::MaterialSpec{}};
    atomic.geometry.effects = {7, 8, 9};
    atomic.geometry.skin = {10, 11};
    atomic.geometry.breakable = {12, 13, 14, 15};
    atomic.geometry.uvAnimations = {{}, {{}, {{16, 17}, ""}, {{}, "placeholder"}}};
    record.atomics.push_back(atomic);
    return record;
}

std::vector<uint8_t> Write(const model::ClumpRecord& record) {
    std::vector<uint8_t> bytes;
    core::ByteWriter writer(bytes);
    model::WriteClumpRecord(record, writer);
    return bytes;
}

bool SameTexture(const model::PbrTexture& a, const model::PbrTexture& b) {
    return a.name == b.name && a.texCoord == b.texCoord;
}

void CheckPbr(const model::PbrSpec& a, const model::PbrSpec& b) {
    Check(a.present == b.present && a.baseColorTexCoord == b.baseColorTexCoord &&
              a.metallic == b.metallic && a.roughness == b.roughness,
          "record: PBR factors survive");
    Check(SameTexture(a.metallicRoughness, b.metallicRoughness) &&
              SameTexture(a.normal, b.normal) && SameTexture(a.occlusion, b.occlusion) &&
              SameTexture(a.emissive, b.emissive),
          "record: PBR textures survive");
    Check(a.normalScale == b.normalScale && a.occlusionStrength == b.occlusionStrength &&
              std::memcmp(a.emissiveFactor, b.emissiveFactor, sizeof(a.emissiveFactor)) == 0,
          "record: PBR scales and emissive factor survive");
}

void TestRoundTrip() {
    const model::ClumpRecord record = SampleRecord();
    const std::vector<uint8_t> bytes = Write(record);
    core::ByteReader reader(bytes.data(), bytes.size());
    model::ClumpRecord read;
    Check(model::ReadClumpRecord(reader, read), "record: reads back");
    Check(reader.Offset() == bytes.size(), "record: reads every byte");
    Check(Write(read) == bytes, "record: writes the same bytes again");
    if (read.atomics.size() != 1 || read.atomics[0].geometry.materials.size() != 2 ||
        read.frames.size() != 2) {
        Check(false, "record: keeps frames, atomics and materials");
        return;
    }
    const model::GeometryRecord& geometry = read.atomics[0].geometry;
    const model::MeshData& mesh = geometry.mesh;
    Check(mesh.tangents.size() == 3 && mesh.tangents[1].w == -1.0f &&
              mesh.tangents[2].y == 1.0f,
          "record: tangents survive");
    Check(!mesh.normalsWanted && !mesh.lit && mesh.uv1.size() == 6 &&
              mesh.nightColors.size() == 3 && mesh.triangles[0].vertices[2] == 2,
          "record: mesh attributes survive");
    CheckPbr(geometry.materials[0].pbr, record.atomics[0].geometry.materials[0].pbr);
    Check(!geometry.materials[1].pbr.present, "record: a material without PBR stays without");
    Check(geometry.materials[0].specular.texture == "spec" &&
              geometry.materials[0].envMap.frameBufferAlpha &&
              geometry.materials[0].envMap.reflection &&
              geometry.materials[0].envMap.mode == "wave",
          "record: material plugins survive");
    Check(read.frames[1].hanim == std::vector<uint8_t>({1, 2, 3}) &&
              read.frames[1].local.m[12] == 4.0f && read.frames[1].parent == 0,
          "record: frames survive");
    Check(read.atomics[0].matFx && read.atomics[0].skinned && read.atomics[0].pipeline == 7 &&
              geometry.skin.size() == 2 &&
              geometry.effects.size() == 3 && geometry.breakable.size() == 4,
          "record: atomic flags and plugin streams survive");
    const model::UvAnimationSlots& slots =
        geometry.uvAnimations.size() == 2 ? geometry.uvAnimations[1] : model::UvAnimationSlots{};
    Check(geometry.uvAnimations.size() == 2 && geometry.uvAnimations[0].empty() &&
              slots.size() == 3 &&
              slots[0].stream.empty() && slots[0].placeholder.empty() &&
              slots[1].stream == std::vector<uint8_t>({16, 17}) &&
              slots[2].stream.empty() && slots[2].placeholder == "placeholder",
          "record: UV animation slots and placeholders survive");
    Check(mesh.parts.size() == 1 && mesh.parts[0].material == 1 && mesh.parts[0].strip &&
              mesh.parts[0].indices == std::vector<uint32_t>({0, 1, 2, 2}),
          "record: mesh parts survive");
}

// A record may not name UV animations of more materials than it has.
void TestAnimationsBeyondMaterials() {
    model::ClumpRecord record = SampleRecord();
    record.atomics[0].geometry.uvAnimations.resize(3);
    const std::vector<uint8_t> bytes = Write(record);
    core::ByteReader reader(bytes.data(), bytes.size());
    model::ClumpRecord read;
    Check(!model::ReadClumpRecord(reader, read),
          "record: UV animations beyond the materials are rejected");
}

void TestTruncated() {
    const std::vector<uint8_t> bytes = Write(SampleRecord());
    for (size_t cut : {size_t{0}, size_t{5}, bytes.size() / 2, bytes.size() - 1}) {
        core::ByteReader reader(bytes.data(), cut);
        model::ClumpRecord read;
        Check(!model::ReadClumpRecord(reader, read), "record: a cut record is rejected");
    }
}

}  // namespace

void RunRecordTests() {
    TestRoundTrip();
    TestTruncated();
    TestAnimationsBeyondMaterials();
}

}  // namespace tests
