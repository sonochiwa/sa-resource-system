#pragma once

#include "core/patch.h"

#include <cstddef>
#include <cstdint>

// Everything the plugin knows about GTA San Andreas 1.0 US (gta_sa.exe,
// 14,383,616 bytes). Addresses are absolute in the default 0x400000 image.
// The expected bytes were read from the Hoodlum executable and are compared
// with the running image before any hook is created or any function is called.
namespace game {

using core::Site;

// The PE header of 1.0 US; other builds stamp different values.
constexpr uint32_t kTimeDateStamp = 0x427101CA;
constexpr uint32_t kSizeOfImage = 0x1177000;

// Hook targets. Each replaces the instructions listed with a jump.

// CFileLoader::LoadClumpFile(RwStream*, uint32 modelId): push ebx; push ebp;
// mov ebp,[esp+10h]; push esi; mov esi,[ebp*4+CModelInfo::ms_modelInfoPtrs]
inline constexpr auto kLoadClumpFile = Site("CFileLoader::LoadClumpFile", 0x5372D0,
                                            "\x53\x55\x8B\x6C\x24\x10\x56\x8B\x34\xAD\xC8\xB0\xA9");
// CTxdStore::LoadTxd(int, RwStream*): mov eax,[CTxdStore::ms_pTxdPool]; mov ecx,[eax+4]
inline constexpr auto kLoadTxd = Site("CTxdStore::LoadTxd", 0x731DD0,
                                      "\xA1\x0C\x80\xC8\x00\x8B\x48\x04");
// CTxdStore::StartLoadTxd(int, RwStream*): mov ecx,[CTxdStore::ms_pTxdPool]
inline constexpr auto kStartLoadTxd = Site("CTxdStore::StartLoadTxd", 0x731930,
                                           "\x8B\x0D\x0C\x80\xC8\x00\x8B\x51\x04");
// CTxdStore::FinishLoadTxd(int, RwStream*): mov eax,[CTxdStore::ms_pTxdPool]; mov ecx,[eax+4]
inline constexpr auto kFinishLoadTxd = Site("CTxdStore::FinishLoadTxd", 0x731E40,
                                            "\xA1\x0C\x80\xC8\x00\x8B\x48\x04");
// CGame::Process(): sub esp,0Ch; push ebx; push esi; push edi
inline constexpr auto kGameProcess = Site("CGame::Process", 0x53BEE0,
                                          "\x83\xEC\x0C\x53\x56\x57");

// RenderWare functions (all __cdecl).
inline constexpr core::CodeSite kRwFunctions[] = {
    Site("RwFrameCreate", 0x7F0410, "\xA1\x24\x7B\xC9\x00\x8B\x0D\x6C"),
    Site("RwFrameAddChild", 0x7F0B00, "\x8B\x4C\x24\x08\x56\x57\x8B\x41"),
    Site("RwFrameUpdateObjects", 0x7F0910, "\x8B\x44\x24\x04\x33\xC9\x8B\x90"),
    Site("RpClumpCreate", 0x74A290, "\xA1\x24\x7B\xC9\x00\x8B\x0D\xAC"),
    Site("RpClumpDestroy", 0x74A310, "\x53\x55\x56\x8B\x74\x24\x10\x57"),
    Site("RpClumpAddAtomic", 0x74A490, "\x8B\x44\x24\x04\x56\x8B\x74\x24"),
    Site("RpAtomicCreate", 0x749C50, "\xA1\x24\x7B\xC9\x00\x8B\x0D\xAC"),
    Site("RpAtomicSetFrame", 0x74BF20, "\x8B\x44\x24\x08\x56\x8B\x74\x24"),
    Site("RpAtomicSetGeometry", 0x749D40, "\x56\x8B\x74\x24\x08\x57\x8B\x7C"),
    Site("RpGeometryCreate", 0x74CA90, "\x8B\x44\x24\x04\x83\xEC\x08\x53"),
    Site("RpGeometryDestroy", 0x74CCC0, "\x56\x8B\x74\x24\x08\x66\x8B\x46"),
    Site("RpGeometryLock", 0x74C7D0, "\x8B\x44\x24\x08\x56\x8B\x74\x24"),
    Site("RpGeometryUnlock", 0x74C800, "\x83\xEC\x24\x53\x8B\x5C\x24\x2C"),
    Site("RpMorphTargetCalcBoundingSphere", 0x74C200, "\x83\xEC\x2C\x56\x57\x8B\x7C\x24"),
    Site("RpMaterialCreate", 0x74D990, "\x51\xA1\x24\x7B\xC9\x00\x8B\x0D"),
    Site("RpMaterialDestroy", 0x74DA20, "\x56\x8B\x74\x24\x08\x66\x8B\x46"),
    Site("RpMaterialSetTexture", 0x74DBC0, "\x56\x57\x8B\x7C\x24\x10\x85\xFF"),
    Site("_rpMaterialListAppendMaterial", 0x74E350, "\x83\xEC\x08\x56\x8B\x74\x24\x10"),
    Site("RpMatFXMaterialSetEffects", 0x811C80, "\xA1\x74\xAB\xC9\x00\x55\x8B\x6C"),
    Site("RpMatFXMaterialSetupEnvMap", 0x811ED0, "\x51\xA1\x74\xAB\xC9\x00\x8B\x4C"),
    Site("RpMatFXMaterialSetEnvMapFrameBufferAlpha", 0x812610, "\xA1\x74\xAB\xC9\x00\x53\x56\x57"),
    Site("RpMatFXMaterialSetEnvMapCoefficient", 0x812680, "\xA1\x74\xAB\xC9\x00\x53\x56\x57"),
    Site("RpMatFXAtomicEnableEffects", 0x811C00, "\xA1\x84\xAB\xC9\x00\x56\x57\x8B"),
    Site("RpMatFXMaterialGetEffects", 0x812140, "\x8B\x44\x24\x04\x8B\x0D\x74\xAB"),
    Site("RpMatFXMaterialGetEnvMapTexture", 0x8126F0, "\x8B\x44\x24\x04\x8B\x0D\x74\xAB"),
    Site("RpMatFXMaterialGetEnvMapCoefficient", 0x8127E0, "\x8B\x44\x24\x04\x8B\x0D\x74\xAB"),
    Site("RwTextureRead", 0x7F3AC0, "\xA1\x24\x7B\xC9\x00\x8B\x0D\x4C"),
    Site("RwTextureDestroy", 0x7F3820, "\x56\x8B\x74\x24\x08\x8B\x56\x54"),
    Site("RwTexDictionaryFindNamedTexture", 0x7F39F0, "\x8B\x44\x24\x04\x53\x83\xC0\x08"),
    Site("RwRasterGetNumLevels", 0x7FB160, "\x8B\x4C\x24\x04\x8A\x41\x23\x84"),
    Site("RwStreamOpen", 0x7ECEF0, "\xA1\x24\x7B\xC9\x00\x8B\x0D\x2C"),
    Site("RwStreamClose", 0x7ECE20, "\x83\xEC\x08\x56\x8B\x74\x24\x10"),
    Site("RwStreamFindChunk", 0x7ED2D0, "\x83\xEC\x0C\x8D\x44\x24\x04\x8D"),
    Site("RwStreamReadChunkHeaderInfo", 0x7ED590, "\x83\xEC\x0C\x8D\x44\x24\x08\x8D"),
    Site("RwStreamSkip", 0x7ECD00, "\x8B\x44\x24\x08\x83\xEC\x08\x85"),
    // RpSkinAtomicSetType: push esi; mov esi,[esp+0Ch]; push rwID_MATERIALEFFECTSPLUGIN
    Site("RpSkinAtomicSetType", 0x7C7830, "\x56\x8B\x74\x24\x0C\x68\x20\x01\x00\x00"),
    // RpSkinGeometryGetSkin: mov ecx,[skinGeometryPluginOffset]
    Site("RpSkinGeometryGetSkin", 0x7C7550, "\x8B\x44\x24\x04\x8B\x0D\xA8\x78\xC9\x00"),
    // RpSkinAtomicGetHAnimHierarchy: mov ecx,[skinAtomicPluginOffset]
    Site("RpSkinAtomicGetHAnimHierarchy", 0x7C7540, "\x8B\x44\x24\x04\x8B\x0D\xA4\x78\xC9\x00"),
};

// Game functions and plugin callbacks.
inline constexpr core::CodeSite kGameFunctions[] = {
    // Installs FindTextureCB so RwTextureRead searches vehicle.txd first.
    Site("CVehicleModelInfo::UseCommonVehicleTexDicationary", 0x4C75A0, "\xE8\x4B\xBF\x32\x00\xE9"),
    Site("CVehicleModelInfo::StopUsingCommonVehicleTexDicationary", 0x4C75C0,
         "\xA1\xA0\xE6\xB4\x00\x50\xE8"),
    // Stores CCollisionPlugin::ms_currentModel.
    Site("CCollisionPlugin::SetModelInfo", 0x41B350, "\x8B\x44\x24\x04\xA3\xE0\x89\x96\x00\xC3"),
    // Clump plugin 0x253F2FA stream reader: builds the CColModel of ms_currentModel.
    Site("ClumpCollisionStreamRead", 0x41B1D0, "\x64\xA1\x00\x00\x00\x00\x6A\xFF"),
    // Material plugin 0x253F2FC (reflection) and 0x253F2F6 (specular) readers.
    Site("CCustomCarEnvMapPipeline::pluginEnvMatStreamReadCB", 0x5D9660,
         "\x8B\x44\x24\x08\x8B\x54\x24\x04\x83\xEC"),
    Site("CCustomCarEnvMapPipeline::pluginSpecMatStreamReadCB", 0x5D9880,
         "\x8B\x44\x24\x0C\x8B\x0D\xCC\x12\x8D\x00"),
    // Geometry plugin 0x253F2F9 (night vertex colours) reader.
    Site("CCustomBuildingDNPipeline::pluginExtraVertColourStreamReadCB", 0x5D6DE0,
         "\xA1\xBC\x12\x8D\x00\x55\x8B\x6C"),
    Site("CStreaming::RequestModel", 0x4087E0, "\x53\x8B\x5C\x24\x0C\x55\x8B\x6C"),
    Site("CStreaming::LoadAllRequestedModels", 0x40EA10, "\xE9\x49\xBA\xFF\xFF"),
    Site("CStreaming::SetModelIsDeletable", 0x409C10, "\x56\x8B\x74\x24\x08\x8D\x04\xB6"),
    // SetFrameNodeName: mov eax,[gNodeNamePluginOffset]
    Site("SetFrameNodeName", 0x72FB00, "\xA1\x5C\x7C\xC8\x00\x85\xC0"),
    // CVisibilityPlugins::GetAtomicId: mov ecx,[ms_atomicPluginOffset]
    Site("CVisibilityPlugins::GetAtomicId", 0x732370, "\x8B\x44\x24\x04\x8B\x0D\x8C\x60\x8D\x00"),
    Site("CVisibilityPlugins::GetFrameHierarchyId", 0x732A20, "\x8B\x44\x24\x04\x90\xE9"),
    // CCustomCarEnvMapPipeline::GetFxEnvShininess: mov ecx,[ms_envMapPluginOffset]
    Site("CCustomCarEnvMapPipeline::GetFxEnvShininess", 0x5D8AD0,
         "\x8B\x44\x24\x04\x8B\x0D\xC4\x12\x8D\x00"),
    // Geometry plugin 0x253F2F8 (2dfx) reader: mov eax,[C2dEffect::ms_nTxdSlot]
    Site("Rwt2dEffectPluginDataChunkReadCallBack", 0x6F9FD0,
         "\xA1\x48\x49\x8D\x00\x81\xEC\x7C\x01\x00\x00"),
    // RpGeometryGet2dFxCount: mov ecx,[g2dEffectPluginOffset]
    Site("RpGeometryGet2dFxCount", 0x4C4340, "\x8B\x44\x24\x04\x8B\x0D\xE0\xA1\xC3\x00"),
    // CVehicleModelInfo::FindTextureCB: mov eax,[vehicleTxd]
    Site("CVehicleModelInfo::FindTextureCB", 0x4C7510, "\xA1\x88\xE6\xB4\x00\x83\xEC\x20"),
    // Frame plugin 0x11E (HAnim) stream reader, registered by RpHAnimPluginAttach:
    // sub esp,0Ch; mov eax,[hAnimFramePluginOffset]; push ebx
    Site("HAnim frame plugin stream reader", 0x7C4A00, "\x83\xEC\x0C\xA1\xC8\xB8\xC9\x00\x53"),
    // Geometry plugin 0x116 (skin) stream reader, registered by RpSkinPluginAttach.
    Site("Skin geometry plugin stream reader", 0x7C6D20, "\x81\xEC\x14\x02\x00\x00\x53\x55\x56"),
};

// Indices into the tables above, in the same order.
enum RwFunction : size_t {
    kRwFrameCreate, kRwFrameAddChild, kRwFrameUpdateObjects, kRpClumpCreate, kRpClumpDestroy,
    kRpClumpAddAtomic, kRpAtomicCreate, kRpAtomicSetFrame, kRpAtomicSetGeometry,
    kRpGeometryCreate, kRpGeometryDestroy, kRpGeometryLock, kRpGeometryUnlock,
    kRpMorphTargetCalcBoundingSphere, kRpMaterialCreate, kRpMaterialDestroy,
    kRpMaterialSetTexture, kRpMaterialListAppendMaterial, kRpMatFXMaterialSetEffects,
    kRpMatFXMaterialSetupEnvMap, kRpMatFXMaterialSetEnvMapFrameBufferAlpha,
    kRpMatFXMaterialSetEnvMapCoefficient, kRpMatFXAtomicEnableEffects, kRpMatFXMaterialGetEffects,
    kRpMatFXMaterialGetEnvMapTexture, kRpMatFXMaterialGetEnvMapCoefficient, kRwTextureRead,
    kRwTextureDestroy, kRwTexDictionaryFindNamedTexture, kRwRasterGetNumLevels,
    kRwStreamOpen, kRwStreamClose, kRwStreamFindChunk, kRwStreamReadChunkHeaderInfo,
    kRwStreamSkip, kRpSkinAtomicSetType, kRpSkinGeometryGetSkin, kRpSkinAtomicGetHAnimHierarchy,
    kRwFunctionCount,
};
static_assert(kRwFunctionCount == sizeof(kRwFunctions) / sizeof(kRwFunctions[0]));

enum GameFunction : size_t {
    kUseCommonVehicleTexDictionary, kStopUsingCommonVehicleTexDictionary,
    kCollisionSetModelInfo, kClumpCollisionStreamRead, kEnvMatStreamRead, kSpecMatStreamRead,
    kExtraVertColourStreamRead, kRequestModel, kLoadAllRequestedModels,
    kSetModelIsDeletable, kSetFrameNodeName, kGetAtomicId, kGetFrameHierarchyId,
    kGetFxEnvShininess, k2dEffectStreamRead, kGet2dFxCount, kFindVehicleTexture,
    kHAnimFrameStreamRead, kSkinGeometryStreamRead, kGameFunctionCount,
};
static_assert(kGameFunctionCount == sizeof(kGameFunctions) / sizeof(kGameFunctions[0]));

// Globals. Each is read by one of the verified functions above.
// CModelInfo::ms_modelInfoPtrs, read by CFileLoader::LoadClumpFile.
constexpr uintptr_t kModelInfoPointers = 0xA9B0C8;
// CTxdStore::ms_pTxdPool, read by CTxdStore::LoadTxd.
constexpr uintptr_t kTxdPool = 0xC8800C;
// gNodeNamePluginOffset, read by SetFrameNodeName.
constexpr uintptr_t kNodeNamePluginOffset = 0xC87C5C;
// CVisibilityPlugins::ms_atomicPluginOffset, read by GetAtomicId.
constexpr uintptr_t kAtomicVisibilityOffset = 0x8D608C;
// CCustomCarEnvMapPipeline::ms_envMapPluginOffset, read by GetFxEnvShininess.
constexpr uintptr_t kEnvMapPluginOffset = 0x8D12C4;
// CCustomCarEnvMapPipeline::ms_specularMapPluginOffset, read by pluginSpecMatStreamReadCB.
constexpr uintptr_t kSpecMapPluginOffset = 0x8D12CC;
// CCustomBuildingDNPipeline::ms_extraVertColourPluginOffset, read by its stream reader.
constexpr uintptr_t kNightColourPluginOffset = 0x8D12BC;
// C2dEffect::g2dEffectPluginOffset, read by RpGeometryGet2dFxCount.
constexpr uintptr_t k2dEffectPluginOffset = 0xC3A1E0;
// vehicleTxd, the vehicle.txd dictionary, read by CVehicleModelInfo::FindTextureCB.
constexpr uintptr_t kVehicleTxd = 0xB4E688;
// Plugin offsets of the HAnim frame data (int32 bone ID, RpHAnimHierarchy*),
// read by the HAnim frame reader; of the skin geometry data (RpSkin*), read
// by RpSkinGeometryGetSkin; of the skin atomic data (RpHAnimHierarchy*), read
// by RpSkinAtomicGetHAnimHierarchy.
constexpr uintptr_t kHAnimFramePluginOffset = 0xC9B8C8;
constexpr uintptr_t kSkinGeometryPluginOffset = 0xC978A8;
constexpr uintptr_t kSkinAtomicPluginOffset = 0xC978A4;

// CBaseModelInfo: uint16 m_nRefCount, int16 m_nTxdIndex, uint8 m_n2dfxCount,
// CColModel* m_pColModel, RwObject* m_pRwObject, and the vtable slots
// GetModelType() and CClumpModelInfo::SetClump(RpClump*).
constexpr size_t kModelInfoRefCount = 0x08;
constexpr size_t kModelInfoTxdIndex = 0x0A;
constexpr size_t kModelInfo2dfxCount = 0x0D;
constexpr size_t kModelInfoColModel = 0x14;
constexpr size_t kModelInfoRwObject = 0x1C;
constexpr size_t kModelInfoGetModelType = 0x10;
constexpr size_t kModelInfoSetClump = 0x40;
// ModelInfoType MODEL_INFO_VEHICLE and MODEL_INFO_PED.
constexpr uint8_t kModelInfoTypeVehicle = 6;
constexpr uint8_t kModelInfoTypePed = 7;

// CVehicleModelInfo: eVehicleType m_nVehicleType, uint8 m_nNumDoors and
// CVehicleStructure* m_pVehicleStruct.
constexpr size_t kVehicleType = 0x3C;
constexpr size_t kVehicleNumDoors = 0x4C;
constexpr size_t kVehicleStructure = 0x5C;
// CFileLoader::LoadClumpFile sets m_nNumDoors of MODEL_JOURNEY to 2 after
// SetClump, whatever doors its hierarchy has.
constexpr int32_t kJourneyModelId = 508;
constexpr uint8_t kJourneyDoors = 2;
// CVehicleModelInfo: uint8 m_anPrimaryColors[8] followed by the secondary,
// tertiary and quaternary arrays, uint8 m_nNumColorVariations and int16
// m_anRemapTxds[4] (TXD slots of the paintjobs, -1 when unused).
constexpr size_t kVehicleColours = 0x2B0;
constexpr size_t kVehicleColourSlots = 8;
constexpr size_t kVehicleNumColours = 0x2D0;
constexpr size_t kVehicleRemapTxds = 0x2FA;
constexpr size_t kVehicleRemapCount = 4;

// CVehicleStructure: CVector m_avDummyPos[15] at 0, UpgradePosnDesc
// m_aUpgrades[18] of 0x20 bytes, RpAtomic* m_apExtras[6], uint8
// m_nNumExtras and uint32 m_nMaskComponentsDamagable.
constexpr size_t kStructDummyCount = 15;
constexpr size_t kStructUpgrades = 0xB4;
constexpr size_t kStructUpgradeCount = 18;
// UpgradePosnDesc: CVector m_vPosition at 0, CQuaternion m_qRotation at 0xC,
// int32 m_nParentComponentId.
constexpr size_t kUpgradeSize = 0x20;
constexpr size_t kUpgradeRotation = 0x0C;
constexpr size_t kUpgradeParent = 0x1C;
constexpr size_t kStructExtras = 0x2F4;
constexpr size_t kStructNumExtras = 0x30C;
constexpr size_t kStructDamageableMask = 0x310;

// CFileLoader::LoadAtomicFile(RwStream*, uint32 modelId): push ebx; push ebp; mov ebp,[esp+10h]
inline constexpr auto kLoadAtomicFile = Site("CFileLoader::LoadAtomicFile", 0x5371F0,
                                             "\x53\x55\x8B\x6C\x24\x10\x8B\x0C\xAD\xC8\xB0\xA9");
// World object and weapon functions; the first four read the globals below.
inline constexpr core::CodeSite kObjectFunctions[] = {
    Site("CFileLoader::SetRelatedModelInfoCB", 0x537150, "\xA1\x40\x18\xB7\x00\x8B\x0C\x85"),
    Site("BreakableStreamRead", 0x59CEC0, "\x8B\x44\x24\x0C\x8B\x0D\x38\x42\xBB\x00"),
    Site("PipelineStreamRead", 0x72FB90, "\x8B\x44\x24\x08\x8B\x4C\x24\x0C\x8B\x15\x80\x60\x8D"),
    Site("GetPipelineID", 0x72FC40, "\x8B\x44\x24\x04\x8B\x0D\x80\x60\x8D\x00"),
    Site("CKeyGen::GetUppercaseKey", 0x53CF30, "\x56\x57\x8B\x7C\x24\x0C\x8A\x07\x83\xCE\xFF"),
    Site("RtAnimAnimationStreamRead", 0x7CD220, "\x83\xEC\x20\x8D\x44\x24\x04\x53\x55\x56\x57"),
    Site("RpMaterialSetUVAnim", 0x7CC3B0, "\x53\x55\x56\x8B\x74\x24\x14\x8B\x5C\x24\x10"),
    Site("RpUVAnimDestroy", 0x7CC0C0, "\x56\x8B\x74\x24\x08\x8B\x46\x14\x8B\x48\x40"),
    Site("RpMaterialUVAnimExists", 0x7CC530, "\x8B\x4C\x24\x04\x8B\x15\xD0\xB8\xC9\x00\x33\xC0"),
};
enum ObjectFunction : size_t {
    kSetRelatedModelInfo, kBreakableStreamRead, kPipelineStreamRead, kGetPipelineId,
    kGetUppercaseKey, kAnimationStreamRead, kMaterialSetUvAnim, kUvAnimDestroy,
    kMaterialUvAnimExists, kObjectFunctionCount,
};
static_assert(kObjectFunctionCount == sizeof(kObjectFunctions) / sizeof(kObjectFunctions[0]));
// gAtomicModelId and the breakable and pipeline plugin offsets.
constexpr uintptr_t kAtomicModelId = 0xB71840;
constexpr uintptr_t kBreakablePluginOffset = 0xBB4238;
constexpr uintptr_t kPipelinePluginOffset = 0x8D6080;
// CBaseModelInfo::m_nKey (the uppercase name hash), the vtable slot of
// AsDamageAtomicModelInfoPtr() (non-null for damageable IDE lines) and
// CDamageAtomicModelInfo::m_pDamagedAtomic.
constexpr size_t kModelInfoKey = 0x04;
constexpr size_t kModelInfoAsDamageAtomic = 0x08;
constexpr size_t kModelInfoDamagedAtomic = 0x20;
// The high byte of CBaseModelInfo::m_nFlags; bit 7 is
// bUseCommonVehicleDictionary, which CAtomicModelInfo::
// SetupVehicleUpgradeFlags sets for the upgrade parts carmods.dat names.
constexpr size_t kModelInfoFlagsHigh = 0x13;
constexpr uint8_t kModelInfoCommonVehicleTxd = 0x80;
// MODEL_INFO_ATOMIC, MODEL_INFO_TIME, MODEL_INFO_WEAPON and MODEL_INFO_CLUMP.
constexpr uint8_t kModelInfoTypeAtomic = 1;
constexpr uint8_t kModelInfoTypeTime = 3;
constexpr uint8_t kModelInfoTypeWeapon = 4;
constexpr uint8_t kModelInfoTypeClump = 5;

// eStreamingFlags::STREAMING_GAME_REQUIRED.
constexpr int32_t kStreamingGameRequired = 0x2;
// Streaming IDs of texture dictionaries start after the model IDs.
constexpr int32_t kTxdStreamingBase = 20000;
// The collision plugin reads a whole COL chunk into PC_Scratch (16 KB).
constexpr uint32_t kCollisionScratchSize = 16384;

// Debug autotest only; verified when the autotest starts.
// CPad::UpdatePads(): push esi; push edi; jmp. Hooked, and called by
// FrontendIdle right before it reads m_bActivateMenuNextFrame.
inline constexpr auto kUpdatePads = Site("CPad::UpdatePads", 0x541DD0,
                                         "\x56\x57\xE9\x36\x1A\xEC\xFF");
inline constexpr core::CodeSite kAutotestSites[] = {
    // WinMain's game state switch: mov eax,[gGameState]; cmp eax,9
    Site("WinMain game state switch", 0x748A93, "\xA1\xC0\xD4\xC8\x00\x83\xF8\x09"),
    // FrontendIdle: mov al,[FrontEndMenuManager.m_bActivateMenuNextFrame];
    // test al,al; jz; mov [FrontEndMenuManager.m_bMenuActive],1
    Site("FrontendIdle menu activation", 0x53E790,
         "\xA0\x7B\x67\xBA\x00\x84\xC0\x74\x07\xC6\x05\xA4\x67\xBA\x00\x01"),
    // FrontendIdle: mov eax,[RsGlobal.quit]
    Site("FrontendIdle quit check", 0x53E7AA, "\xA1\x50\x70\xC1\x00"),
    Site("CStreaming::RemoveModel", 0x4089A0, "\x56\x8B\x74\x24\x08\x57\x8D\x3C\xB6"),
    Site("CBaseModelInfo::Get2dEffect", 0x4C4C70, "\x53\x55\x8B\xD9\x8B\x03\x0F\xB6\x6B\x0D"),
    Site("RwRasterLock", 0x7FB2D0, "\x8B\x44\x24\x08\x8B\x54\x24\x0C"),
    Site("RwRasterUnlock", 0x7FAEC0, "\xA1\x24\x7B\xC9\x00\x56\x8B\x74"),
    // The Direct3D 9 raster plugin destructor: mov eax,[_RwD3D9RasterExtOffset]
    Site("D3D9 raster destructor", 0x4C9A80, "\xA1\xE0\xE9\xB4\x00\x56\x57"),
    // The RpSkin accessors, which fix the field offsets of game::RpSkin:
    // mov eax,[esp+4]; mov eax,[eax+offset]; ret
    Site("RpSkinGetNumBones", 0x7C77E0, "\x8B\x44\x24\x04\x8B\x00\xC3"),
    Site("RpSkinGetSkinToBoneMatrices", 0x7C7810, "\x8B\x44\x24\x04\x8B\x40\x0C\xC3"),
    Site("RpSkinGetVertexBoneIndices", 0x7C7800, "\x8B\x44\x24\x04\x8B\x40\x14\xC3"),
    Site("RpSkinGetVertexBoneWeights", 0x7C77F0, "\x8B\x44\x24\x04\x8B\x40\x18\xC3"),
};
enum AutotestSite : size_t {
    kGameStateSwitch, kMenuActivation, kQuitCheck, kRemoveModel, kGet2dEffect, kRasterLock,
    kRasterUnlock, kD3D9RasterDestructor, kSkinGetNumBones, kSkinGetSkinToBoneMatrices,
    kSkinGetVertexBoneIndices, kSkinGetVertexBoneWeights, kAutotestSiteCount,
};
static_assert(kAutotestSiteCount == sizeof(kAutotestSites) / sizeof(kAutotestSites[0]));
// gGameState and its values eGameState 2-4 (logo movie, title, intro movie),
// 5 (GAME_STATE_FRONTEND_LOADING) and 7 (GAME_STATE_FRONTEND_IDLE).
constexpr uintptr_t kGameState = 0xC8D4C0;
constexpr int32_t kGameStatePlayingLogo = 2;
constexpr int32_t kGameStateTitle = 3;
constexpr int32_t kGameStatePlayingIntro = 4;
constexpr int32_t kGameStateFrontendLoading = 5;
constexpr int32_t kGameStateFrontendIdle = 7;
// FrontEndMenuManager.m_bActivateMenuNextFrame and m_bMenuActive.
constexpr uintptr_t kMenuActivateNextFrame = 0xBA677B;
constexpr uintptr_t kMenuActive = 0xBA67A4;
// RsGlobal.quit: the main loop ends and the game shuts down.
constexpr uintptr_t kRsGlobalQuit = 0xC17050;
// _RwD3D9RasterExtOffset, read by the D3D9 raster destructor; the D3DFORMAT of
// a raster sits at offset 0x18 of its extension.
constexpr uintptr_t kD3D9RasterExtOffset = 0xB4E9E0;
constexpr size_t kD3D9RasterFormat = 0x18;
// rwRASTERLOCKREAD.
constexpr int32_t kRasterLockRead = 0x02;

}  // namespace game
