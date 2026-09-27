#pragma once

#include "game/rw_types.h"

#include <cstddef>
#include <cstdint>

// Game objects and functions other than RenderWare itself.
namespace game {

// The model info of an ID, or nullptr for a free or out-of-range ID.
void* ModelInfo(int32_t modelId);
bool IsVehicleModel(void* modelInfo);
int16_t ModelTxdIndex(void* modelInfo);
int32_t VehicleType(void* modelInfo);
RpClump* ModelClump(void* modelInfo);
uint16_t ModelRefCount(void* modelInfo);
// The CColModel of the model, or nullptr.
const uint8_t* ModelColModel(void* modelInfo);
uint8_t Model2dfxCount(void* modelInfo);
// CBaseModelInfo::Get2dEffect; Debug autotest only (its site is verified there).
const uint8_t* Model2dEffect(void* modelInfo, int32_t index);
void SetModelClump(void* modelInfo, RpClump* clump);

// CVehicleModelInfo::m_anRemapTxds: TXD slots of the model's paintjobs, -1 unused.
int16_t RemapTxdSlot(void* modelInfo, size_t index);
void SetRemapTxdSlot(void* modelInfo, size_t index, int16_t slot);
// Replaces the model's colour combinations (at most eight) with palette
// indices: primary, secondary, tertiary, quaternary.
void SetVehicleColours(void* modelInfo, const uint8_t (*combinations)[4], size_t count);
void SetVehicleDoorCount(void* modelInfo, uint8_t doors);

// CTxdStore slots.
RwTexDictionary* TxdDictionary(int32_t index);
int16_t TxdRefCount(int32_t index);

// Makes RwTextureRead look in vehicle.txd before the current dictionary,
// as the game does while it reads a vehicle or an upgrade.
void UseCommonVehicleTexDictionary();
void StopUsingCommonVehicleTexDictionary();

// Builds the model's CColModel from a whole COL file in memory, the way the
// collision plugin does while RpClumpStreamRead reads a vehicle DFF.
void ReadVehicleCollision(void* modelInfo, const void* data, uint32_t length);

// Feed plugin data through the plugins' own stream readers, so the data is
// allocated from the pools the game frees it to.
void ReadReflectionPlugin(RpMaterial* material, const void* data, uint32_t length);
void ReadSpecularPlugin(RpMaterial* material, const void* data, uint32_t length);
void ReadNightColourPlugin(RpGeometry* geometry, const void* data, uint32_t length);
void Read2dEffectPlugin(RpGeometry* geometry, const void* data, uint32_t length);
uint32_t Geometry2dfxCount(const RpGeometry* geometry);

// The vehicle.txd dictionary, or nullptr before the game loaded it.
RwTexDictionary* VehicleTxd();

void SetFrameName(RwFrame* frame, const char* name);
const char* FrameName(const RwFrame* frame);
int32_t FrameHierarchyId(RwFrame* frame);
uint16_t AtomicVisibilityFlags(const RpAtomic* atomic);

// Reflection plugin data as the game stores it: scale and translation scale
// in 1/8 steps, shininess in 1/255 steps.
struct ReflectionData {
    int8_t scaleX, scaleY;
    int8_t transScaleX, transScaleY;
    uint8_t shininess;
};
bool MaterialReflection(const RpMaterial* material, ReflectionData& data);
bool MaterialSpecular(const RpMaterial* material, float& specularity, const RwTexture*& texture);

void RequestModel(int32_t modelId, int32_t flags);
void LoadAllRequestedModels(bool onlyPriority);
void SetModelIsDeletable(int32_t modelId);
// Debug autotest only (its site is verified there).
void RemoveModel(int32_t modelId);

bool IsPedModel(void* modelInfo);

// HAnim frame data (bone ID, and the node table of a hierarchy) and skin
// geometry data in the DFF stream layout, fed through the plugins' own
// stream readers so the objects are built as from a DFF.
void ReadHAnimPlugin(RwFrame* frame, const void* data, uint32_t length);
void ReadSkinPlugin(RpGeometry* geometry, const void* data, uint32_t length);

// Sets the Pipeline Set plugin value of an atomic, as the DFF reader does.
// Only after the named model hooks verified SetPipelineID.
void SetAtomicPipeline(RpAtomic* atomic, uint32_t pipeline);

// A frame's HAnim bone ID (-1 without one) and the hierarchy it carries.
int32_t FrameBoneId(const RwFrame* frame);
RpHAnimHierarchy* FrameHierarchy(const RwFrame* frame);

// Debug autotest only (the sites are verified there): locks a raster level
// for reading, with the level's size in the raster fields, and the
// D3DFORMAT of the raster.
uint8_t* LockRasterForRead(RwRaster* raster, int32_t level);
void UnlockRaster(RwRaster* raster);
uint32_t RasterDirect3DFormat(const RwRaster* raster);

}  // namespace game
