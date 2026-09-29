#pragma once

#include "core/patch.h"

#include <cstddef>
#include <cstdint>

// Debug autotest only: the sites, globals and struct offsets the autotest uses
// to drive the frontend and dump models (companion of game/addresses.h). The
// sites are verified when the autotest starts.
namespace game {

using core::Site;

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
    kGameStateSwitch, kMenuActivation, kQuitCheck, kGet2dEffect, kRasterLock,
    kRasterUnlock, kD3D9RasterDestructor, kSkinGetNumBones, kSkinGetSkinToBoneMatrices,
    kSkinGetVertexBoneIndices, kSkinGetVertexBoneWeights, kAutotestSiteCount,
};
static_assert(kAutotestSiteCount == sizeof(kAutotestSites) / sizeof(kAutotestSites[0]));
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

// CColModel: CBoundingBox (min, max), CSphere (centre, radius), then
// CCollisionData* at 0x2C.
constexpr size_t kColDataPointer = 0x2C;
// CustomEnvMapPipeMaterialData (Reflection Material plugin data): int8 scale
// and translation scale, uint8 shininess, uint16 frame counter, then the
// RwTexture* at 0x08.
constexpr size_t kReflectionTexture = 0x08;
// CColModel flags byte. The constructor (0x40FB60) sets bit 0x04 and clears
// 0x01 and 0x02 with `and 0FCh; or 4` and keeps bits 0xF8 of the pool memory;
// no loader writes them.
constexpr size_t kColModelFlags = 0x29;
constexpr uint8_t kColModelDefinedFlags = 0x07;
// CCollisionData flags byte (0x07): bUsesDisks 0x01, bHasFaceGroups 0x02,
// bHasShadowInfo 0x04. Every write to it in the COL1-4 loaders (0x537580,
// 0x537EE0, 0x537CE0, 0x537AE0), the constructor (0x40F030, `and dl,0F8h`)
// and CCollisionData::Copy (0x40F120) touches bits 0x07 only; the other bits
// hold whatever the allocation held.
constexpr uint8_t kColDataDefinedFlags = 0x07;
// RxPipeline::pluginId and pluginData: the plugin that made the pipeline and
// its variant (the skin plugin 0x116 with the skin type).
constexpr size_t kPipelinePluginId = 0x2C;

// C2dEffect: CVector position, uint8 type at 0x0C, the type's fields from
// 0x10. A light (tEffectLight) has its colour there, then the distances,
// flags, bytes and the corona and shadow texture pointers.
constexpr size_t k2dEffectType = 0x0C;
constexpr size_t k2dEffectFields = 0x10;
constexpr size_t kLightColour = 0x10;
constexpr size_t kLightDistances = 0x14;
constexpr size_t kLightFlags = 0x24;
constexpr size_t kLightBytes = 0x26;
constexpr size_t kLightCoronaTexture = 0x30;
constexpr size_t kLightShadowTexture = 0x34;
// tEffectRoadsign: after the size, rotation and flags, the pointer to its
// text lines and its atomic.
constexpr size_t kRoadsignText = k2dEffectFields + 0x18;
constexpr size_t kRoadsignAtomic = k2dEffectFields + 0x1C;

// BreakInfo_t: position rule, then counts each followed by their arrays.
constexpr size_t kBreakVertices = 0x04;
constexpr size_t kBreakPositions = 0x08;
constexpr size_t kBreakTexCoords = 0x0C;
constexpr size_t kBreakColours = 0x10;
constexpr size_t kBreakTriangles = 0x14;
constexpr size_t kBreakTriangleData = 0x18;
constexpr size_t kBreakTriangleMaterials = 0x1C;
constexpr size_t kBreakMaterials = 0x20;
constexpr size_t kBreakTextures = 0x24;
constexpr size_t kBreakColourFloats = 0x30;

}  // namespace game
