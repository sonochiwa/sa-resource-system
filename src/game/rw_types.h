#pragma once

#include <cstddef>
#include <cstdint>

// RenderWare 3.6 structures as the PC game lays them out, limited to the
// fields the plugin reads or writes.
namespace game {

struct RwV3d {
    float x, y, z;
};

struct RwRGBA {
    uint8_t red, green, blue, alpha;
};

struct RwTexCoords {
    float u, v;
};

struct RwSphere {
    RwV3d center;
    float radius;
};

struct RwLLLink {
    RwLLLink* next;
    RwLLLink* prev;
};

struct RwLinkList {
    RwLLLink link;
};

struct RwObject {
    uint8_t type;
    uint8_t subType;
    uint8_t flags;
    uint8_t privateFlags;
    void* parent;
};

struct RwMatrix {
    RwV3d right;
    uint32_t flags;
    RwV3d up;
    uint32_t pad1;
    RwV3d at;
    uint32_t pad2;
    RwV3d pos;
    uint32_t pad3;
};

struct RwFrame {
    RwObject object;
    RwLLLink inDirtyListLink;
    RwMatrix modelling;
    RwMatrix ltm;
    RwLinkList objectList;
    RwFrame* child;
    RwFrame* next;
    RwFrame* root;
};
static_assert(sizeof(RwFrame) == 0xA4);

struct RwRaster {
    RwRaster* parent;
    uint8_t* cpPixels;
    uint8_t* palette;
    int32_t width;
    int32_t height;
    int32_t depth;
    int32_t stride;
    int16_t offsetX;
    int16_t offsetY;
    uint8_t type;
    uint8_t flags;
    uint8_t privateFlags;
    uint8_t format;
};

struct RwTexDictionary {
    RwObject object;
    RwLinkList texturesInDict;
    RwLLLink inInstance;
};

struct RwTexture {
    RwRaster* raster;
    RwTexDictionary* dict;
    RwLLLink inDictionary;
    char name[32];
    char mask[32];
    uint32_t filterAddressing;
    int32_t refCount;
};
static_assert(offsetof(RwTexture, refCount) == 0x54);

struct RwSurfaceProperties {
    float ambient;
    float specular;
    float diffuse;
};

struct RpMaterial {
    RwTexture* texture;
    RwRGBA color;
    void* pipeline;
    RwSurfaceProperties surfaceProps;
    int16_t refCount;
    int16_t pad;
};
static_assert(offsetof(RpMaterial, refCount) == 0x18);

struct RpMaterialList {
    RpMaterial** materials;
    int32_t numMaterials;
    int32_t space;
};

struct RpTriangle {
    uint16_t vertIndex[3];
    uint16_t matIndex;
};

struct RpMaterial;

// RpGeometry::mesh: the index lists the pipelines draw, one per material,
// strips when flags has rpMESHHEADERTRISTRIP (0x01); the RpMesh array
// follows the header at firstMeshOffset.
struct RpMeshHeader {
    uint32_t flags;
    uint16_t numMeshes;
    uint16_t serialNum;
    uint32_t totalIndicesInMesh;
    uint32_t firstMeshOffset;
};
static_assert(sizeof(RpMeshHeader) == 0x10);

struct RpMesh {
    uint16_t* indices;
    uint32_t numIndices;
    RpMaterial* material;
};
static_assert(sizeof(RpMesh) == 0x0C);

struct RpGeometry;

struct RpMorphTarget {
    RpGeometry* parentGeom;
    RwSphere boundingSphere;
    RwV3d* verts;
    RwV3d* normals;
};

struct RpGeometry {
    RwObject object;
    uint32_t flags;
    uint16_t lockedSinceLastInst;
    int16_t refCount;
    int32_t numTriangles;
    int32_t numVertices;
    int32_t numMorphTargets;
    int32_t numTexCoordSets;
    RpMaterialList matList;
    RpTriangle* triangles;
    RwRGBA* preLitLum;
    RwTexCoords* texCoords[8];
    void* mesh;
    void* repEntry;
    RpMorphTarget* morphTarget;
};
static_assert(sizeof(RpGeometry) == 0x60);

struct RpClump;

struct RpAtomic {
    RwObject object;
    RwLLLink inFrameList;
    void* sync;
    void* repEntry;
    RpGeometry* geometry;
    RwSphere boundingSphere;
    RwSphere worldBoundingSphere;
    RpClump* clump;
    RwLLLink inClumpLink;
    void* renderCallBack;
    uint8_t interpolator[20];
    uint16_t renderFrame;
    uint16_t pad;
    RwLinkList worldSectors;
    void* pipeline;
};
static_assert(sizeof(RpAtomic) == 0x70);

struct RpClump {
    RwObject object;
    RwLinkList atomicList;
    RwLinkList lightList;
    RwLinkList cameraList;
    RwLLLink inWorldLink;
    void* callback;
};

struct RwMatrixWeights {
    float w0, w1, w2, w3;
};

// RpSkin; the offsets are fixed by the RpSkinGet* accessors (addresses.h).
struct RpSkin {
    uint32_t numBones;
    uint32_t numUsedBones;
    uint8_t* usedBones;
    RwMatrix* skinToBoneMatrices;
    uint32_t maxWeights;
    uint32_t* vertexBoneIndices;
    RwMatrixWeights* vertexBoneWeights;
};

struct RpHAnimNodeInfo {
    int32_t nodeID;
    int32_t nodeIndex;
    int32_t flags;
    RwFrame* frame;
};
static_assert(sizeof(RpHAnimNodeInfo) == 0x10);

// RpHAnimHierarchy as the HAnim frame reader fills it.
struct RpHAnimHierarchy {
    int32_t flags;
    int32_t numNodes;
    RwMatrix* matrices;
    void* matricesUnaligned;
    RpHAnimNodeInfo* nodeInfo;
    RwFrame* parentFrame;
    RpHAnimHierarchy* parentHierarchy;
    int32_t rootParentOffset;
    void* currentAnim;
};
static_assert(sizeof(RpHAnimHierarchy) == 0x24);

struct RwStream {
    int32_t type;
    int32_t accessType;
    int32_t position;
    uint32_t memoryPosition;
    uint32_t memorySize;
    uint8_t* memoryBlock;
    uint8_t unionTail[8];
    int32_t rwOwned;
};
static_assert(sizeof(RwStream) == 0x24);

struct RwMemory {
    const uint8_t* start;
    uint32_t length;
};

struct RwChunkHeaderInfo {
    uint32_t type;
    uint32_t length;
    uint32_t version;
    uint32_t buildNum;
    int32_t isComplex;
};

// rwMATRIXTYPENORMAL and rwMATRIXTYPEORTHOGONAL; both together are
// rwMATRIXTYPEORTHONORMAL.
constexpr uint32_t kMatrixTypeNormal = 0x1;
constexpr uint32_t kMatrixTypeOrthogonal = 0x2;
// RwMatrixOptimize's default tolerance for both, a squared error.
constexpr float kMatrixOptimizeTolerance = 0.01f;

// rpGEOMETRY* format flags.
constexpr uint32_t kGeometryPositions = 0x02;
constexpr uint32_t kGeometryTextured = 0x04;
constexpr uint32_t kGeometryPrelit = 0x08;
constexpr uint32_t kGeometryNormals = 0x10;
constexpr uint32_t kGeometryLight = 0x20;
constexpr uint32_t kGeometryModulateMaterialColor = 0x40;
constexpr uint32_t kGeometryTextured2 = 0x80;
// rpGEOMETRYLOCKALL.
constexpr int32_t kGeometryLockAll = 0xFFF;
// rpMATFXEFFECTBUMPMAP, ENVMAP, BUMPENVMAP, DUAL and DUALUVTRANSFORM.
constexpr int32_t kMatFxBumpMap = 1;
constexpr int32_t kMatFxEnvMap = 2;
constexpr int32_t kMatFxBumpEnvMap = 3;
constexpr int32_t kMatFxDual = 4;
constexpr int32_t kMatFxDualUvTransform = 6;
// RpSkinType rpSKINTYPEGENERIC and rpSKINTYPEMATFX.
constexpr int32_t kSkinTypeGeneric = 1;
constexpr int32_t kSkinTypeMatFx = 2;

// RwTextureFilterMode and RwTextureAddressMode, packed into filterAddressing
// as filter | addressU << 8 | addressV << 12.
constexpr uint32_t kFilterNearest = 1;
constexpr uint32_t kFilterLinear = 2;
constexpr uint32_t kFilterMipNearest = 3;
constexpr uint32_t kFilterMipLinear = 4;
constexpr uint32_t kFilterLinearMipNearest = 5;
constexpr uint32_t kFilterLinearMipLinear = 6;
constexpr uint32_t kAddressWrap = 1;
constexpr uint32_t kAddressMirror = 2;
constexpr uint32_t kAddressClamp = 3;

// rwSTREAMMEMORY, rwSTREAMREAD and the chunk IDs the plugin walks.
constexpr int32_t kStreamMemory = 3;
constexpr int32_t kStreamRead = 1;
constexpr uint32_t kChunkExtension = 0x03;
constexpr uint32_t kChunkClump = 0x10;
constexpr uint32_t kChunkCollisionPlugin = 0x253F2FA;

}  // namespace game
