#pragma once

#include "core/patch.h"

#include <cstddef>
#include <cstdint>

// The PBR render path's view of GTA San Andreas 1.0 US (companion of
// game/addresses.h): the functions it hooks and calls and the globals it
// reads. Every site is verified before the path is switched on.
namespace game {

using core::Site;

// Hook targets. Each replaces the instructions listed with a jump.

// RpMaterialDestroy(RpMaterial*): push esi; mov esi,[esp+8]; mov ax,[esi+18h]
inline constexpr auto kMaterialDestroyHook = Site("RpMaterialDestroy", 0x74DA20,
                                                  "\x56\x8B\x74\x24\x08\x66\x8B\x46\x18");
// RpGeometryDestroy(RpGeometry*): push esi; mov esi,[esp+8]; mov ax,[esi+0Eh]
inline constexpr auto kGeometryDestroyHook = Site("RpGeometryDestroy", 0x74CCC0,
                                                  "\x56\x8B\x74\x24\x08\x66\x8B\x46\x0E");
// CCustomCarEnvMapPipeline::CustomPipeAtomicSetup(RpAtomic*), reached for
// every vehicle and upgrade atomic: push esi; mov esi,[esp+8]; mov eax,[esi+18h]
inline constexpr auto kCarAtomicSetup = Site("CCustomCarEnvMapPipeline::CustomPipeAtomicSetup",
                                             0x5DA610, "\x56\x8B\x74\x24\x08\x8B\x46\x18");
// CCustomBuildingPipeline::CustomPipeAtomicSetup(RpAtomic*): same prologue.
inline constexpr auto kBuildingAtomicSetup = Site(
    "CCustomBuildingPipeline::CustomPipeAtomicSetup", 0x5D7E50, "\x56\x8B\x74\x24\x08\x8B\x46\x18");
// CCustomBuildingDNPipeline::CustomPipeAtomicSetup(RpAtomic*): push esi;
// mov esi,[esp+8]; push edi; mov edi,[esi+18h]
inline constexpr auto kNightAtomicSetup = Site(
    "CCustomBuildingDNPipeline::CustomPipeAtomicSetup", 0x5D71C0,
    "\x56\x8B\x74\x24\x08\x57\x8B\x7E\x18");
// RpSkinAtomicSetType(RpAtomic*, RpSkinType), which gives skinned atomics
// the skin pipeline: push esi; mov esi,[esp+0Ch]; push 120h
inline constexpr auto kSkinAtomicSetType = Site("RpSkinAtomicSetType", 0x7C7830,
                                                "\x56\x8B\x74\x24\x0C\x68\x20\x01\x00\x00");

// Functions the path calls (all __cdecl).
inline constexpr core::CodeSite kRenderFunctions[] = {
    Site("RxPipelineCreate", 0x8057B0, "\xA1\x24\x7B\xC9\x00\x8B\x0D\x60"),
    Site("RxPipelineLock", 0x806990, "\x83\xEC\x08\x55\x56\x8B\x74\x24"),
    Site("RxLockedPipeUnlock", 0x805F40, "\x83\xEC\x14\x53\x8B\x5C\x24\x1C"),
    Site("RxLockedPipeAddFragment", 0x806BE0, "\x83\xEC\x18\x53\x55\x8B\x6C\x24"),
    Site("RxNodeDefinitionGetD3D9AtomicAllInOne", 0x7582E0, "\xB8\x38\x63\x8D\x00\xC3"),
    Site("RxNodeDefinitionGetD3D9SkinAtomicAllInOne", 0x7CB2A0, "\xB8\x08\xED\x8D\x00\xC3"),
    Site("RxD3D9AllInOneSetInstanceCallBack", 0x757380, "\x8B\x44\x24\x04\x8B\x54\x24\x08"),
    Site("RxD3D9AllInOneGetInstanceCallBack", 0x757390, "\x8B\x44\x24\x04\x8B\x48\x14\x8B\x01"),
    Site("RxD3D9AllInOneSetReinstanceCallBack", 0x7573A0, "\x8B\x44\x24\x04\x8B\x54\x24\x08"),
    Site("RxD3D9AllInOneGetReinstanceCallBack", 0x7573B0,
         "\x8B\x44\x24\x04\x8B\x48\x14\x8B\x41\x04"),
    Site("RxD3D9AllInOneSetLightingCallBack", 0x7573C0, "\x8B\x44\x24\x04\x8B\x54\x24\x08"),
    Site("RxD3D9AllInOneGetLightingCallBack", 0x7573D0,
         "\x8B\x44\x24\x04\x8B\x48\x14\x8B\x41\x08"),
    Site("RxD3D9AllInOneSetRenderCallBack", 0x7573E0, "\x8B\x44\x24\x04\x8B\x54\x24\x08"),
    Site("RxD3D9AllInOneGetRenderCallBack", 0x7573F0, "\x8B\x44\x24\x04\x8B\x48\x14\x8B\x41\x0C"),
    Site("RwD3D9CreateVertexShader", 0x7FAC60, "\x8B\x54\x24\x08\xA1\x28\x7C\xC9\x00"),
    Site("RwD3D9CreatePixelShader", 0x7FACC0, "\x8B\x54\x24\x08\xA1\x28\x7C\xC9\x00"),
    Site("_rwD3D9SetVertexShaderConstant", 0x7FACA0, "\x8B\x54\x24\x0C\xA1\x28\x7C\xC9\x00"),
    Site("_rwD3D9SetPixelShaderConstant", 0x7FAD00, "\x8B\x54\x24\x0C\xA1\x28\x7C\xC9\x00"),
    Site("_rwD3D9SetVertexShader", 0x7F9FB0, "\xA1\x48\x24\x8E\x00\x56"),
    Site("_rwD3D9SetPixelShader", 0x7F9FF0, "\xA1\x4C\x24\x8E\x00\x56"),
    Site("RwD3D9CreateVertexDeclaration", 0x7FAA30, "\x53\x55\x8B\x6C\x24\x0C\x56\x57"),
    Site("_rwD3D9SetVertexDeclaration", 0x7F9F70, "\xA1\x44\x24\x8E\x00\x56"),
    Site("RwD3D9SetStreamSource", 0x7FA030, "\x53\x56\x57\x8B\x7C\x24\x10"),
    Site("_rwD3D9SetIndices", 0x7FA1C0, "\x8B\x44\x24\x04\x8B\x0D\x50\x24\x8E\x00"),
    Site("_rwD3D9DrawIndexedPrimitive", 0x7FA320, "\xE8\xDB\x1E\x00\x00\x8B\x54\x24\x18"),
    Site("RwD3D9SetTexture", 0x7FDE70, "\x53\x8B\x5C\x24\x08\x33\xD2\x56"),
    Site("RwD3D9SetRenderState", 0x7FC2D0, "\x8B\x44\x24\x04\x8B\x4C\x24\x08"),
    Site("RwD3D9GetRenderState", 0x7FC320, "\x8B\x44\x24\x04\x8B\x54\x24\x08"),
    Site("_rwD3D9RenderStateVertexAlphaEnable", 0x7FE0A0, "\x8B\x4C\x24\x04\x33\xD2\x3B\xCA"),
    Site("_rwD3D9VSSetActiveWorldMatrix", 0x764650, "\x55\x8B\xEC\x8B\x45\x08\x33\xC9"),
    Site("_rwD3D9VSGetComposedTransformMatrix", 0x7646E0, "\x55\x8B\xEC\xA1\x64\x7C\xC9\x00"),
    Site("_rwD3D9EnableClippingIfNeeded", 0x756D90, "\xA1\x24\x7B\xC9\x00\x56\x8B\x30"),
    Site("RwFrameGetLTM", 0x7F0990, "\x56\x8B\x74\x24\x08\x8B\x86\xA0\x00\x00\x00"),
    Site("RpSkinGeometryGetSkin", 0x7C7550, "\x8B\x44\x24\x04\x8B\x0D\xA8\x78\xC9\x00"),
    Site("_rpD3D9SkinVertexShaderMatrixUpdate", 0x7C78A0,
         "\x8B\x44\x24\x08\x8B\x0D\xA4\x78\xC9\x00"),
};

enum RenderFunction : size_t {
    kRxPipelineCreate, kRxPipelineLock, kRxLockedPipeUnlock, kRxLockedPipeAddFragment,
    kGetAtomicAllInOne, kGetSkinAllInOne, kSetInstanceCallBack, kGetInstanceCallBack,
    kSetReinstanceCallBack, kGetReinstanceCallBack, kSetLightingCallBack, kGetLightingCallBack,
    kSetRenderCallBack, kGetRenderCallBack, kCreateVertexShader, kCreatePixelShader,
    kSetVertexShaderConstant, kSetPixelShaderConstant, kSetVertexShader, kSetPixelShader,
    kCreateVertexDeclaration, kSetVertexDeclaration, kSetStreamSource, kSetIndices,
    kDrawIndexedPrimitive, kSetTexture, kSetRenderState, kGetRenderState,
    kVertexAlphaEnable, kSetActiveWorldMatrix, kGetComposedTransformMatrix,
    kEnableClippingIfNeeded, kRwFrameGetLtm, kSkinGeometryGetSkin, kSkinMatrixUpdate,
    kRenderFunctionCount,
};
static_assert(kRenderFunctionCount == sizeof(kRenderFunctions) / sizeof(kRenderFunctions[0]));

// Globals.
// _RwD3DDevice (IDirect3DDevice9*), read by RwD3D9CreateVertexShader.
constexpr uintptr_t kDirect3DDevice = 0xC97C28;
// RwEngineInstance; its first field is the current camera.
constexpr uintptr_t kRwEngineInstance = 0xC97B24;
// The world lights: pAmbient, pDirect, pExtraDirectionals[6] and their count.
constexpr uintptr_t kAmbientLight = 0xC886E8;
constexpr uintptr_t kDirectLight = 0xC886EC;
constexpr uintptr_t kExtraDirectionals = 0xC886F0;
constexpr uintptr_t kExtraDirectionalCount = 0xC88708;
constexpr size_t kMaxExtraDirectionals = 6;
// AmbientLightColourForFrame and DirectionalLightColourForFrame: this
// frame's timecycle colours before the per-entity multiplier.
constexpr uintptr_t kFrameAmbientColour = 0xC886D4;
constexpr uintptr_t kFrameDirectionalColour = 0xC886B4;
// CCarFXRenderer's environment light multiplier (gSpecIntensity), set per
// vehicle by CRenderer::SetupLightingForEntity.
constexpr uintptr_t kEnvMapLightMultiplier = 0x8D12D0;
// gpWhiteTexture, the engine's white texture.
constexpr uintptr_t kWhiteTexture = 0xB4E3EC;
// The pipelines the game creates at start-up.
constexpr uintptr_t kCarPipeline = 0xC02D24;
constexpr uintptr_t kBuildingPipeline = 0xC02C68;
constexpr uintptr_t kNightPipeline = 0xC02C1C;
// RpSkinGlobals.pipelines: the Direct3D 9 vertex shader skin pipeline.
constexpr uintptr_t kSkinPipeline = 0xC978C4;

}  // namespace game
