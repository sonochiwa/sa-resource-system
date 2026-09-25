#pragma once

#include "game/rw_types.h"

#include <cstdint>

// Game objects and functions other than RenderWare itself.
namespace game {

// The model info of an ID, or nullptr for a free or out-of-range ID.
void* ModelInfo(int32_t modelId);
bool IsVehicleModel(void* modelInfo);
int16_t ModelTxdIndex(void* modelInfo);
int32_t VehicleType(void* modelInfo);
RpClump* ModelClump(void* modelInfo);
void SetModelClump(void* modelInfo, RpClump* clump);

// CTxdStore slots.
RwTexDictionary* TxdDictionary(int32_t index);
bool SetTxdDictionary(int32_t index, RwTexDictionary* dictionary);
void SetupTxdParent(int32_t index);

// Makes RwTextureRead look in vehicle.txd before the current dictionary,
// as the game does while it reads a vehicle or an upgrade.
void UseCommonVehicleTexDictionary();
void StopUsingCommonVehicleTexDictionary();

// Reads the collision chunk of a vehicle DFF into the model info the way the
// clump plugin does during RpClumpStreamRead.
void ReadVehicleCollision(void* modelInfo, RwStream* stream, uint32_t length);

// Feed plugin data through the plugins' own stream readers, so the data is
// allocated from the pools the game frees it to.
void ReadReflectionPlugin(RpMaterial* material, const void* data, uint32_t length);
void ReadSpecularPlugin(RpMaterial* material, const void* data, uint32_t length);
void ReadNightColourPlugin(RpGeometry* geometry, const void* data, uint32_t length);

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

}  // namespace game
