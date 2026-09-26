#include "game/rw_api.h"

#include "game/addresses.h"

namespace game {
namespace {

template <typename Signature>
Signature* At(RwFunction function) {
    return reinterpret_cast<Signature*>(kRwFunctions[function].address);
}

}  // namespace

RwFrame* RwFrameCreate() {
    return At<RwFrame*()>(kRwFrameCreate)();
}

RwFrame* RwFrameAddChild(RwFrame* parent, RwFrame* child) {
    return At<RwFrame*(RwFrame*, RwFrame*)>(kRwFrameAddChild)(parent, child);
}

RwFrame* RwFrameUpdateObjects(RwFrame* frame) {
    return At<RwFrame*(RwFrame*)>(kRwFrameUpdateObjects)(frame);
}

RpClump* RpClumpCreate() {
    return At<RpClump*()>(kRpClumpCreate)();
}

int32_t RpClumpDestroy(RpClump* clump) {
    return At<int32_t(RpClump*)>(kRpClumpDestroy)(clump);
}

RpClump* RpClumpAddAtomic(RpClump* clump, RpAtomic* atomic) {
    return At<RpClump*(RpClump*, RpAtomic*)>(kRpClumpAddAtomic)(clump, atomic);
}

RpAtomic* RpAtomicCreate() {
    return At<RpAtomic*()>(kRpAtomicCreate)();
}

RpAtomic* RpAtomicSetFrame(RpAtomic* atomic, RwFrame* frame) {
    return At<RpAtomic*(RpAtomic*, RwFrame*)>(kRpAtomicSetFrame)(atomic, frame);
}

RpAtomic* RpAtomicSetGeometry(RpAtomic* atomic, RpGeometry* geometry, uint32_t flags) {
    return At<RpAtomic*(RpAtomic*, RpGeometry*, uint32_t)>(kRpAtomicSetGeometry)(
        atomic, geometry, flags);
}

RpGeometry* RpGeometryCreate(int32_t numVertices, int32_t numTriangles, uint32_t format) {
    return At<RpGeometry*(int32_t, int32_t, uint32_t)>(kRpGeometryCreate)(
        numVertices, numTriangles, format);
}

int32_t RpGeometryDestroy(RpGeometry* geometry) {
    return At<int32_t(RpGeometry*)>(kRpGeometryDestroy)(geometry);
}

RpGeometry* RpGeometryLock(RpGeometry* geometry, int32_t lockMode) {
    return At<RpGeometry*(RpGeometry*, int32_t)>(kRpGeometryLock)(geometry, lockMode);
}

RpGeometry* RpGeometryUnlock(RpGeometry* geometry) {
    return At<RpGeometry*(RpGeometry*)>(kRpGeometryUnlock)(geometry);
}

RpMorphTarget* RpMorphTargetCalcBoundingSphere(const RpMorphTarget* target, RwSphere* sphere) {
    return At<RpMorphTarget*(const RpMorphTarget*, RwSphere*)>(
        kRpMorphTargetCalcBoundingSphere)(target, sphere);
}

RpMaterial* RpMaterialCreate() {
    return At<RpMaterial*()>(kRpMaterialCreate)();
}

int32_t RpMaterialDestroy(RpMaterial* material) {
    return At<int32_t(RpMaterial*)>(kRpMaterialDestroy)(material);
}

RpMaterial* RpMaterialSetTexture(RpMaterial* material, RwTexture* texture) {
    return At<RpMaterial*(RpMaterial*, RwTexture*)>(kRpMaterialSetTexture)(material, texture);
}

int32_t RpMaterialListAppendMaterial(RpMaterialList* list, RpMaterial* material) {
    return At<int32_t(RpMaterialList*, RpMaterial*)>(kRpMaterialListAppendMaterial)(list,
                                                                                    material);
}

RpMaterial* RpMatFXMaterialSetEffects(RpMaterial* material, int32_t effects) {
    return At<RpMaterial*(RpMaterial*, int32_t)>(kRpMatFXMaterialSetEffects)(material, effects);
}

RpMaterial* RpMatFXMaterialSetupEnvMap(RpMaterial* material, RwTexture* texture, RwFrame* frame,
                                       int32_t useFrameBufferAlpha, float coefficient) {
    return At<RpMaterial*(RpMaterial*, RwTexture*, RwFrame*, int32_t, float)>(
        kRpMatFXMaterialSetupEnvMap)(material, texture, frame, useFrameBufferAlpha, coefficient);
}

RpMaterial* RpMatFXMaterialSetEnvMapFrameBufferAlpha(RpMaterial* material, int32_t use) {
    return At<RpMaterial*(RpMaterial*, int32_t)>(kRpMatFXMaterialSetEnvMapFrameBufferAlpha)(
        material, use);
}

RpMaterial* RpMatFXMaterialSetEnvMapCoefficient(RpMaterial* material, float coefficient) {
    return At<RpMaterial*(RpMaterial*, float)>(kRpMatFXMaterialSetEnvMapCoefficient)(
        material, coefficient);
}

RpAtomic* RpMatFXAtomicEnableEffects(RpAtomic* atomic) {
    return At<RpAtomic*(RpAtomic*)>(kRpMatFXAtomicEnableEffects)(atomic);
}

int32_t RpMatFXMaterialGetEffects(const RpMaterial* material) {
    return At<int32_t(const RpMaterial*)>(kRpMatFXMaterialGetEffects)(material);
}

RwTexture* RpMatFXMaterialGetEnvMapTexture(const RpMaterial* material) {
    return At<RwTexture*(const RpMaterial*)>(kRpMatFXMaterialGetEnvMapTexture)(material);
}

float RpMatFXMaterialGetEnvMapCoefficient(const RpMaterial* material) {
    return At<float(const RpMaterial*)>(kRpMatFXMaterialGetEnvMapCoefficient)(material);
}

RwTexture* RwTextureRead(const char* name, const char* maskName) {
    return At<RwTexture*(const char*, const char*)>(kRwTextureRead)(name, maskName);
}

RwTexture* RwTextureCreate(RwRaster* raster) {
    return At<RwTexture*(RwRaster*)>(kRwTextureCreate)(raster);
}

int32_t RwTextureDestroy(RwTexture* texture) {
    return At<int32_t(RwTexture*)>(kRwTextureDestroy)(texture);
}

RwTexture* RwTextureSetName(RwTexture* texture, const char* name) {
    return At<RwTexture*(RwTexture*, const char*)>(kRwTextureSetName)(texture, name);
}

RwTexDictionary* RwTexDictionaryCreate() {
    return At<RwTexDictionary*()>(kRwTexDictionaryCreate)();
}

int32_t RwTexDictionaryDestroy(RwTexDictionary* dictionary) {
    return At<int32_t(RwTexDictionary*)>(kRwTexDictionaryDestroy)(dictionary);
}

RwTexture* RwTexDictionaryAddTexture(RwTexDictionary* dictionary, RwTexture* texture) {
    return At<RwTexture*(RwTexDictionary*, RwTexture*)>(kRwTexDictionaryAddTexture)(dictionary,
                                                                                   texture);
}

RwTexture* RwTexDictionaryFindNamedTexture(RwTexDictionary* dictionary, const char* name) {
    return At<RwTexture*(RwTexDictionary*, const char*)>(kRwTexDictionaryFindNamedTexture)(
        dictionary, name);
}

RwRaster* RwRasterCreate(int32_t width, int32_t height, int32_t depth, int32_t flags) {
    return At<RwRaster*(int32_t, int32_t, int32_t, int32_t)>(kRwRasterCreate)(width, height,
                                                                              depth, flags);
}

int32_t RwRasterDestroy(RwRaster* raster) {
    return At<int32_t(RwRaster*)>(kRwRasterDestroy)(raster);
}

uint8_t* RwRasterLock(RwRaster* raster, uint8_t level, int32_t lockMode) {
    return At<uint8_t*(RwRaster*, uint8_t, int32_t)>(kRwRasterLock)(raster, level, lockMode);
}

RwRaster* RwRasterUnlock(RwRaster* raster) {
    return At<RwRaster*(RwRaster*)>(kRwRasterUnlock)(raster);
}

int32_t RwRasterGetNumLevels(RwRaster* raster) {
    return At<int32_t(RwRaster*)>(kRwRasterGetNumLevels)(raster);
}

RwStream* RwStreamOpen(int32_t type, int32_t accessType, const void* data) {
    return At<RwStream*(int32_t, int32_t, const void*)>(kRwStreamOpen)(type, accessType, data);
}

int32_t RwStreamClose(RwStream* stream, void* data) {
    return At<int32_t(RwStream*, void*)>(kRwStreamClose)(stream, data);
}

int32_t RwStreamFindChunk(RwStream* stream, uint32_t type, uint32_t* length, uint32_t* version) {
    return At<int32_t(RwStream*, uint32_t, uint32_t*, uint32_t*)>(kRwStreamFindChunk)(
        stream, type, length, version);
}

RwStream* RwStreamReadChunkHeaderInfo(RwStream* stream, RwChunkHeaderInfo* info) {
    return At<RwStream*(RwStream*, RwChunkHeaderInfo*)>(kRwStreamReadChunkHeaderInfo)(stream,
                                                                                    info);
}

RwStream* RwStreamSkip(RwStream* stream, uint32_t offset) {
    return At<RwStream*(RwStream*, uint32_t)>(kRwStreamSkip)(stream, offset);
}

RpAtomic* RpSkinAtomicSetType(RpAtomic* atomic, int32_t type) {
    return At<RpAtomic*(RpAtomic*, int32_t)>(kRpSkinAtomicSetType)(atomic, type);
}

RpSkin* RpSkinGeometryGetSkin(const RpGeometry* geometry) {
    return At<RpSkin*(const RpGeometry*)>(kRpSkinGeometryGetSkin)(geometry);
}

RpHAnimHierarchy* RpSkinAtomicGetHAnimHierarchy(const RpAtomic* atomic) {
    return At<RpHAnimHierarchy*(const RpAtomic*)>(kRpSkinAtomicGetHAnimHierarchy)(atomic);
}

}  // namespace game
