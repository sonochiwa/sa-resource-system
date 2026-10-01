#include "render/mesh_draw.h"

#include "game/game_api.h"
#include "game/render_api.h"
#include "game/plugin_types.h"
#include "game/rw_api.h"
#include "render/geometry_table.h"
#include "render/material_table.h"
#include "render/scene_lighting.h"
#include "render/shader_set.h"

#include <windows.h>

#include <cmath>

namespace render {
namespace {

// Texture stages of pbr.ps.hlsl.
enum Stage : uint32_t {
    kStageBaseColour,
    kStageMetallicRoughness,
    kStageNormal,
    kStageOcclusion,
    kStageEmissive,
    kStageEnvironment,
    kStageCount,
};
constexpr uint32_t kWorldRegister = 4;
constexpr uint32_t kBoneRegister = 8;
constexpr uint32_t kMeshRegisters = 5;
// The environment map of materials without one: the game's vehicle
// reflection texture from vehicle.txd.
constexpr char kDefaultEnvironment[] = "xvehicleenv128";
constexpr float kGamma = 2.2f;

struct MeshConstants {
    float baseColour[4];
    float material[4];
    float emissive[4];
    float texCoords[4];
    float shading[4];
};
static_assert(sizeof(MeshConstants) == kMeshRegisters * 4 * sizeof(float));

game::RwTexture* g_defaultEnvironment = nullptr;
RenderStats g_stats;
int64_t g_ticks = 0;

game::RwTexture* OrWhite(game::RwTexture* texture) {
    return texture ? texture : game::WhiteTexture();
}

game::RwTexture* EnvironmentOf(const game::RpMaterial* material) {
    if (game::RpMatFXMaterialGetEffects(material) == game::kMatFxEnvMap) {
        game::RwTexture* texture = game::RpMatFXMaterialGetEnvMapTexture(material);
        if (texture) {
            return texture;
        }
    }
    if (!g_defaultEnvironment && game::VehicleTxd()) {
        g_defaultEnvironment =
            game::RwTexDictionaryFindNamedTexture(game::VehicleTxd(), kDefaultEnvironment);
    }
    return OrWhite(g_defaultEnvironment);
}

float ToLinear(uint8_t value) {
    return std::pow(static_cast<float>(value) / 255.0f, kGamma);
}

MeshConstants ConstantsFor(const game::RpMaterial* material, const PbrMaterial& pbr,
                           uint32_t flags, const SceneConstants& scene) {
    MeshConstants constants = {};
    const bool modulate = (flags & game::kRenderModulateMaterialColor) != 0;
    const game::RwRGBA& colour = material->color;
    constants.baseColour[0] = modulate ? ToLinear(colour.red) : 1.0f;
    constants.baseColour[1] = modulate ? ToLinear(colour.green) : 1.0f;
    constants.baseColour[2] = modulate ? ToLinear(colour.blue) : 1.0f;
    constants.baseColour[3] = modulate ? static_cast<float>(colour.alpha) / 255.0f : 1.0f;
    constants.material[0] = pbr.metallic;
    constants.material[1] = pbr.roughness;
    constants.material[2] = pbr.normalScale;
    constants.material[3] = pbr.occlusion ? pbr.occlusionStrength : 0.0f;
    for (int i = 0; i < 3; ++i) {
        constants.emissive[i] = pbr.emissive[i];
    }
    constants.emissive[3] = pbr.normal ? 1.0f : 0.0f;
    constants.texCoords[0] = static_cast<float>(pbr.baseColorTexCoord);
    constants.texCoords[1] = static_cast<float>(pbr.metallicRoughnessTexCoord);
    constants.texCoords[2] = static_cast<float>(pbr.normalTexCoord);
    constants.texCoords[3] = static_cast<float>(pbr.occlusionTexCoord);
    constants.shading[0] = static_cast<float>(pbr.emissiveTexCoord);
    for (int i = 1; i < 4; ++i) {
        constants.shading[i] = scene.shading[i];
    }
    return constants;
}

// World matrix rows: object x, y, z to world, with the translation in w.
void UploadWorld(const game::RwMatrix& ltm) {
    const float rows[3][4] = {
        {ltm.right.x, ltm.up.x, ltm.at.x, ltm.pos.x},
        {ltm.right.y, ltm.up.y, ltm.at.y, ltm.pos.y},
        {ltm.right.z, ltm.up.z, ltm.at.z, ltm.pos.z},
    };
    game::SetVertexShaderConstant(kWorldRegister, rows, 3);
}

void BindStreams(const game::RxD3D9ResEntryHeader& header, const StreamLayout& layout,
                 void* tangents) {
    for (uint32_t i = 0; i < 2; ++i) {
        const game::RxD3D9VertexStream& stream = header.vertexStream[i];
        if (stream.vertexBuffer) {
            game::SetStreamSource(i, stream.vertexBuffer, stream.offset, stream.stride);
        }
    }
    if (tangents) {
        game::SetStreamSource(layout.tangentStream, tangents, 0, sizeof(float) * 4);
    }
    game::SetStreamSource(layout.constantStream, ConstantStream(), 0, 0);
}

void Restore(const StreamLayout& layout) {
    game::SetVertexShader(nullptr);
    game::SetPixelShader(nullptr);
    for (uint32_t stage = kStageMetallicRoughness; stage < kStageCount; ++stage) {
        game::SetTexture(nullptr, stage);
    }
    game::SetStreamSource(layout.tangentStream, nullptr, 0, 0);
    game::SetStreamSource(layout.constantStream, nullptr, 0, 0);
}

}  // namespace

bool DrawPbrMeshes(const MeshBatch& batch, game::RxD3D9InstanceData* const* meshes,
                   size_t count) {
    if (count == 0) {
        return true;
    }
    LARGE_INTEGER start = {};
    QueryPerformanceCounter(&start);
    const ShaderSet& shaders = Shaders();
    void* vertexShader = batch.boneRows ? shaders.skinVertex : shaders.rigidVertex;
    game::RwFrame* frame = static_cast<game::RwFrame*>(batch.atomic->object.parent);
    const game::RwMatrix* ltm = frame ? game::FrameLtm(frame) : nullptr;
    void* tangents = TangentBuffer(batch.atomic->geometry);
    const StreamLayout layout = LayoutFor(batch.header->vertexDeclaration, tangents != nullptr);
    if (!vertexShader || !shaders.pixel || !layout.declaration || !ltm || !ConstantStream()) {
        return false;
    }

    game::EnableClippingIfNeeded(batch.atomic, game::kObjectAtomic);
    game::SetActiveWorldMatrix(ltm);
    float transform[16] = {};
    game::GetComposedTransformMatrix(transform);
    game::SetVertexShaderConstant(0, transform, 4);
    UploadWorld(*ltm);
    if (batch.boneRows) {
        game::SetVertexShaderConstant(kBoneRegister, batch.boneRows, batch.boneRegisters);
    }
    // The building pipelines pass their own flags; the geometry's say how the
    // material colour and the lights apply.
    const uint32_t flags = batch.flags | batch.atomic->geometry->flags;
    const bool lit = (flags & game::kRenderLight) != 0;
    const bool prelit = (flags & game::kRenderPrelit) != 0;
    const SceneConstants scene = GatherScene(batch.dynamic, lit, prelit, batch.vehicle);
    game::SetPixelShaderConstant(kSceneFirstRegister, &scene, kSceneRegisters);

    game::SetVertexDeclaration(layout.declaration);
    game::SetVertexShader(vertexShader);
    game::SetPixelShader(shaders.pixel);
    game::SetIndices(batch.header->indexBuffer);
    BindStreams(*batch.header, layout, tangents);

    for (size_t i = 0; i < count; ++i) {
        const game::RxD3D9InstanceData& mesh = *meshes[i];
        const game::RpMaterial* material = mesh.material;
        const PbrMaterial* pbr = FindMaterial(material);
        if (!pbr) {
            continue;
        }
        game::SetTexture(OrWhite(material->texture), kStageBaseColour);
        game::SetTexture(OrWhite(pbr->metallicRoughness), kStageMetallicRoughness);
        game::SetTexture(OrWhite(pbr->normal), kStageNormal);
        game::SetTexture(OrWhite(pbr->occlusion), kStageOcclusion);
        game::SetTexture(OrWhite(pbr->emissiveTexture), kStageEmissive);
        game::SetTexture(EnvironmentOf(material), kStageEnvironment);
        game::SetVertexAlpha(mesh.vertexAlpha != 0 || material->color.alpha != 255);
        const MeshConstants constants = ConstantsFor(material, *pbr, flags, scene);
        game::SetPixelShaderConstant(0, &constants, kMeshRegisters);
        game::DrawIndexedPrimitive(batch.header->primType, static_cast<int32_t>(mesh.minVert), 0,
                                   mesh.numVertices, mesh.startIndex, mesh.numPrimitives);
    }
    Restore(layout);
    LARGE_INTEGER end = {};
    QueryPerformanceCounter(&end);
    g_ticks += end.QuadPart - start.QuadPart;
    g_stats.meshes += count;
    return true;
}

void CountPbrAtomic() {
    ++g_stats.atomics;
}

RenderStats TakeRenderStats() {
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    RenderStats stats = g_stats;
    stats.milliseconds =
        1000.0 * static_cast<double>(g_ticks) / static_cast<double>(frequency.QuadPart);
    g_stats = {};
    g_ticks = 0;
    return stats;
}

}  // namespace render
