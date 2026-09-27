#pragma once

#include "game/rw_types.h"

#include <cstddef>
#include <cstdint>

// The RenderWare 3.6 Direct3D 9 pipeline structures of the PC game, limited
// to the fields the PBR render path reads or writes.
namespace game {

struct RwRGBAReal {
    float red, green, blue, alpha;
};

struct RxNodeDefinition {
    const char* name;
};

struct RxPipelineNode {
    RxNodeDefinition* nodeDef;
    uint32_t numOutputs;
    uint32_t* outputs;
    void* slotClusterRefs;
    uint32_t* slotsContinue;
    void* privateData;
    uint32_t* inputToClusterSlot;
    void* topSortData;
    void* initializationData;
    uint32_t initializationDataSize;
};
static_assert(sizeof(RxPipelineNode) == 0x28);

struct RxPipeline {
    int32_t locked;
    uint32_t numNodes;
    RxPipelineNode* nodes;
    uint8_t unused[0x20];
    uint32_t pluginId;
    uint32_t pluginData;
};
static_assert(offsetof(RxPipeline, pluginId) == 0x2C);

struct RwResEntry {
    RwLLLink link;
    int32_t size;
    void* owner;
    RwResEntry** ownerRef;
    void* destroyNotify;
};
static_assert(sizeof(RwResEntry) == 0x18);

struct RxD3D9VertexStream {
    void* vertexBuffer;
    uint32_t offset;
    uint32_t stride;
    uint16_t geometryFlags;
    uint8_t managed;
    uint8_t dynamicLock;
};
static_assert(sizeof(RxD3D9VertexStream) == 0x10);

// Follows its RwResEntry directly; the meshes follow the header.
struct RxD3D9ResEntryHeader {
    uint32_t serialNumber;
    uint32_t numMeshes;
    void* indexBuffer;
    uint32_t primType;
    RxD3D9VertexStream vertexStream[2];
    int32_t useOffsets;
    void* vertexDeclaration;
    uint32_t totalNumIndex;
    uint32_t totalNumVertex;
};
static_assert(sizeof(RxD3D9ResEntryHeader) == 0x40);

struct RxD3D9InstanceData {
    uint32_t numIndex;
    uint32_t minVert;
    RpMaterial* material;
    int32_t vertexAlpha;
    void* vertexShader;
    uint32_t baseIndex;
    uint32_t numVertices;
    uint32_t startIndex;
    uint32_t numPrimitives;
};
static_assert(sizeof(RxD3D9InstanceData) == 0x24);

// RxD3D9AllInOneRenderCallBack.
using RenderCallback = void(__cdecl*)(RwResEntry* entry, void* object, uint8_t type,
                                      uint32_t flags);

// The private data of the skin node: the callbacks of RenderWare's vertex
// shader path. MeshRender draws one mesh; End finishes the atomic.
struct SkinNodeCallbacks {
    void* render;
    void* lighting;
    void* begin;
    void* vertexShaderLighting;
    void* getMaterialShader;
    void(__cdecl* meshRender)(RxD3D9ResEntryHeader* header, RxD3D9InstanceData* mesh,
                              const void* descriptor, const void* dispatch);
    void(__cdecl* end)(void* object, uint32_t type, void* descriptor);
};

// RpLight: RwObjectHasFrame, radius, colour.
struct RpLight {
    RwObject object;
    RwLLLink inFrameList;
    void* sync;
    float radius;
    RwRGBAReal color;
    float minusCosAngle;
};
static_assert(offsetof(RpLight, color) == 0x18);

// RwCamera: RwObjectHasFrame, then the planes at 0x80.
struct RwCamera {
    RwObject object;
    uint8_t unused[0x78];
    float nearPlane;
    float farPlane;
    float fogPlane;
};
static_assert(offsetof(RwCamera, farPlane) == 0x84);

// RpSkin: bone count, then the remap tables the vertex shader path uses when
// an atomic has more bones than one draw can take.
struct RpSkin {
    uint32_t numBones;
    uint8_t unused[0x2C];
    void* meshBoneRemapIndices;
    void* meshBoneRLECount;
};
static_assert(offsetof(RpSkin, meshBoneRemapIndices) == 0x30);

// rpLIGHTLIGHTATOMICS: the light is on for atomics.
constexpr uint8_t kLightLightsAtomics = 0x01;
// rpLIGHTDIRECTIONAL.
constexpr uint8_t kLightDirectional = 0x01;
// rpGEOMETRY flags the render callbacks receive.
constexpr uint32_t kRenderTextured = 0x04;
constexpr uint32_t kRenderPrelit = 0x08;
constexpr uint32_t kRenderLight = 0x20;
constexpr uint32_t kRenderModulateMaterialColor = 0x40;
// rpATOMIC, the object type of atomic render callbacks.
constexpr uint8_t kObjectAtomic = 1;

}  // namespace game
