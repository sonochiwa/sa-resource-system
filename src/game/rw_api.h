#pragma once

#include "game/rw_types.h"

#include <cstddef>
#include <cstdint>

// The game's own RenderWare functions. Callable only after
// VerifyExecutable() succeeded, and only on the game thread.
namespace game {

RwFrame* RwFrameCreate();
RwFrame* RwFrameAddChild(RwFrame* parent, RwFrame* child);
RwFrame* RwFrameUpdateObjects(RwFrame* frame);

RpClump* RpClumpCreate();
int32_t RpClumpDestroy(RpClump* clump);
RpClump* RpClumpAddAtomic(RpClump* clump, RpAtomic* atomic);

RpAtomic* RpAtomicCreate();
RpAtomic* RpAtomicSetFrame(RpAtomic* atomic, RwFrame* frame);
RpAtomic* RpAtomicSetGeometry(RpAtomic* atomic, RpGeometry* geometry, uint32_t flags);

RpGeometry* RpGeometryCreate(int32_t numVertices, int32_t numTriangles, uint32_t format);
int32_t RpGeometryDestroy(RpGeometry* geometry);
RpGeometry* RpGeometryLock(RpGeometry* geometry, int32_t lockMode);
RpGeometry* RpGeometryUnlock(RpGeometry* geometry);
RpMorphTarget* RpMorphTargetCalcBoundingSphere(const RpMorphTarget* target, RwSphere* sphere);

RpMaterial* RpMaterialCreate();
int32_t RpMaterialDestroy(RpMaterial* material);
RpMaterial* RpMaterialSetTexture(RpMaterial* material, RwTexture* texture);
int32_t RpMaterialListAppendMaterial(RpMaterialList* list, RpMaterial* material);

RpMaterial* RpMatFXMaterialSetEffects(RpMaterial* material, int32_t effects);
RpMaterial* RpMatFXMaterialSetupEnvMap(RpMaterial* material, RwTexture* texture, RwFrame* frame,
                                       int32_t useFrameBufferAlpha, float coefficient);
RpMaterial* RpMatFXMaterialSetEnvMapFrameBufferAlpha(RpMaterial* material, int32_t use);
RpMaterial* RpMatFXMaterialSetEnvMapCoefficient(RpMaterial* material, float coefficient);
RpAtomic* RpMatFXAtomicEnableEffects(RpAtomic* atomic);
int32_t RpMatFXMaterialGetEffects(const RpMaterial* material);
RwTexture* RpMatFXMaterialGetEnvMapTexture(const RpMaterial* material);
float RpMatFXMaterialGetEnvMapCoefficient(const RpMaterial* material);
RpMaterial* RpMatFXMaterialSetupBumpMap(RpMaterial* material, RwTexture* texture, RwFrame* frame,
                                        float coefficient);
RpMaterial* RpMatFXMaterialSetBumpMapCoefficient(RpMaterial* material, float coefficient);
RpMaterial* RpMatFXMaterialSetupDualTexture(RpMaterial* material, RwTexture* texture,
                                            int32_t sourceBlend, int32_t destinationBlend);

RwTexture* RwTextureRead(const char* name, const char* maskName);
int32_t RwTextureDestroy(RwTexture* texture);
RwTexture* RwTexDictionaryFindNamedTexture(RwTexDictionary* dictionary, const char* name);

int32_t RwRasterGetNumLevels(RwRaster* raster);

RwStream* RwStreamOpen(int32_t type, int32_t accessType, const void* data);
int32_t RwStreamClose(RwStream* stream, void* data);
int32_t RwStreamFindChunk(RwStream* stream, uint32_t type, uint32_t* length, uint32_t* version);
RwStream* RwStreamReadChunkHeaderInfo(RwStream* stream, RwChunkHeaderInfo* info);
RwStream* RwStreamSkip(RwStream* stream, uint32_t offset);

// The unread bytes of a memory stream, such as the streaming buffer a
// resource was read into; false for other streams.
bool MemoryStreamBytes(const RwStream* stream, const uint8_t*& data, size_t& size);

RpAtomic* RpSkinAtomicSetType(RpAtomic* atomic, int32_t type);
RpSkin* RpSkinGeometryGetSkin(const RpGeometry* geometry);
RpHAnimHierarchy* RpSkinAtomicGetHAnimHierarchy(const RpAtomic* atomic);

}  // namespace game
