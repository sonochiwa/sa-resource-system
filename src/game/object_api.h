#pragma once

#include "game/rw_types.h"

#include <cstdint>

// Game functions and data of world object and weapon model infos. Callable
// after VerifyObjectSites() succeeded, on the game thread.
namespace game {

// Checks the functions of kObjectFunctions; the hook site is checked by its
// installer, since the autotest verifies again after the hook went live.
bool VerifyObjectSites();

// CBaseModelInfo::GetModelType(): 1 atomic, 3 time, 4 weapon, 5 clump, ...
uint8_t ModelType(void* modelInfo);
// CBaseModelInfo::m_nKey, the uppercase hash of the model name.
uint32_t ModelKey(void* modelInfo);
// CBaseModelInfo::AsDamageAtomicModelInfoPtr() != nullptr.
bool IsDamageAtomicModel(void* modelInfo);
// bUseCommonVehicleDictionary: a vehicle upgrade part, whose textures
// CFileLoader::LoadAtomicFile looks up in vehicle.txd first.
bool UsesCommonVehicleTxd(void* modelInfo);
// CKeyGen::GetUppercaseKey.
uint32_t UppercaseKey(const char* name);

// Hands an atomic of a loaded clump to the model info the way
// CFileLoader::LoadAtomicFile does: SetRelatedModelInfoCB with
// gAtomicModelId set, which picks SetAtomic or SetDamagedAtomic by the
// "_dam" frame name suffix and gives the atomic a frame of its own.
void SetRelatedModelInfo(int32_t modelId, RpAtomic* atomic, RpClump* clump);

// Plugin data fed through the plugins' own stream readers.
void ReadBreakablePlugin(RpGeometry* geometry, const void* data, uint32_t length);
void ReadPipelinePlugin(RpAtomic* atomic, const void* data, uint32_t length);
uint32_t AtomicPipelineId(RpAtomic* atomic);

// An RpUVAnim from the payload of an Anim Animation chunk, with one
// reference held by the caller; nullptr when the stream is rejected.
void* ReadUvAnimation(const void* data, uint32_t length);
// The RpUVAnim the UV Animation PLG reader makes for a name its dictionary
// lacks, with one reference held by the caller.
void* CreateUvAnimationPlaceholder(const char* name);
// Plays the animation on the material in a UV animation slot; the material
// takes its own reference.
void SetMaterialUvAnimation(RpMaterial* material, void* animation, uint32_t slot);
void ReleaseUvAnimation(void* animation);
// RpMaterialUVAnimExists.
bool MaterialHasUvAnimation(const RpMaterial* material);

// The parent dictionary of a CTxdStore slot; -1 for none or a free slot.
int32_t TxdParentSlot(int32_t index);

}  // namespace game
