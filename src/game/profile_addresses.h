#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Profile build only: the frame stages the profiler times and the counters
// it reads (companion of game/addresses.h). Each pattern's first form is the
// original entry; "E9 ?? ?? ?? ??" accepts a jump another plugin or the
// Hoodlum relocation put there, which MinHook chains through.
namespace game {

// Idle(void*): one frame of the game's main loop (sub esp,8; then the call
// that starts the stock wait for 14 ms since the last frame, or the jmp
// short over that wait which a frame rate plugin writes there).
inline constexpr core::PatternSite kIdle = {
    "Idle", 0x53E920, "83 EC 08 E8 ?? ?? ?? ??|83 EC 08 EB ??|E9 ?? ?? ?? ??"};
// Idle + 3: E8 while the 14 ms wait is in place, EB when it is jumped over;
// read before the Idle hook is applied.
constexpr uintptr_t kIdleFrameWait = 0x53E923;
constexpr uint8_t kShortJump = 0xEB;
// CCamera::Fade direction 1: the screen fades from black to the scene
// (CCamera::ProcessFade lowers m_fFadeAlpha); a duration of 0 never fades.
constexpr uint16_t kFadeToScene = 1;
constexpr float kFadeSeconds = 0.5f;
// CRenderer::ConstructRenderList(): push ecx; mov eax,[TheCamera...].
inline constexpr core::PatternSite kConstructRenderList = {
    "CRenderer::ConstructRenderList", 0x5556E0, "51 A1 ?? ?? ?? ?? 53 33 DB|E9 ?? ?? ?? ??"};
// CRenderer::PreRender(): mov eax,[CRenderer::ms_nNoOfVisibleLods].
inline constexpr core::PatternSite kPreRender = {"CRenderer::PreRender", 0x553910,
                                                 "A1 40 68 B7 00 53 56|E9 ?? ?? ?? ??"};
// RenderScene(): fld [CWeather::UnderWaterness]; sub esp,8.
inline constexpr core::PatternSite kRenderScene = {"RenderScene", 0x53DF40,
                                                   "D9 05 2C 13 C8 00 83 EC 08|E9 ?? ?? ?? ??"};
// RenderEffects(): call CBirds::Render; call CSkidmarks::Render.
inline constexpr core::PatternSite kRenderEffects = {
    "RenderEffects", 0x53E170, "E8 ?? ?? ?? ?? E8 ?? ?? ?? ??|E9 ?? ?? ?? ??"};
// Render2dStuff(): mov eax,[RwEngineInstance]; sub esp,18h.
inline constexpr core::PatternSite kRender2dStuff = {"Render2dStuff", 0x53E230,
                                                     "A1 24 7B C9 00 83 EC 18|E9 ?? ?? ?? ??"};
// CMirrors::BeforeMainRender(): push ecx; mov eax,[CMirrors::TypeOfMirror].
inline constexpr core::PatternSite kMirrorsBeforeRender = {
    "CMirrors::BeforeMainRender", 0x727140, "51 A1 24 C7 C7 00 53|E9 ?? ?? ?? ??"};
// DoRWStuffStartOfFrame_Horizon(int16 x7 sky colours): clears the camera and
// begins the Direct3D scene (push ecx; fld [...]).
inline constexpr core::PatternSite kStartOfFrame = {
    "DoRWStuffStartOfFrame_Horizon", 0x53D7A0, "51 D9 05 38 50 8D 00|E9 ?? ?? ?? ??"};
// CAudioEngine::Service(), __thiscall on AudioEngine: push esi; push edi;
// mov esi,ecx; then a Hoodlum jump.
inline constexpr core::PatternSite kAudioService = {
    "CAudioEngine::Service", 0x507750, "56 57 8B F1 E9 ?? ?? ?? ??|E9 ?? ?? ?? ??"};
// CStreaming::Update(): mov eax,[ms_numModelsRequested]; mov [...],eax.
inline constexpr core::PatternSite kStreamingUpdate = {
    "CStreaming::Update", 0x40E670, "A1 B8 4C 8E 00 A3 BC 29 B7 00|E9 ?? ?? ?? ??"};
// CdStreamSync(int32 channel): waits on the main thread until the CdStream
// thread has read the channel (a Hoodlum jump).
inline constexpr core::PatternSite kCdStreamSync = {"CdStreamSync", 0x406460, "E9 ?? ?? ?? ??"};
// AtomicDefaultRenderCallBack(RpAtomic*): runs the atomic's pipeline, which
// instances geometry without a resource entry (push esi; mov esi,[esp+8];
// mov eax,[esi+6Ch]).
inline constexpr core::PatternSite kAtomicDefaultRender = {
    "AtomicDefaultRenderCallBack", 0x7491C0, "56 8B 74 24 08 8B 46 6C|E9 ?? ?? ?? ??"};
// RwResourcesAllocateResEntry(void* owner, RwResEntry** ownerRef, int32 size,
// destroyNotify): the instance data of every newly instanced object.
inline constexpr core::PatternSite kAllocateResEntry = {
    "RwResourcesAllocateResEntry", 0x807ED0, "83 EC 08 53 56 57 8B 7C 24 20|E9 ?? ?? ?? ??"};

// CStreaming::ms_memoryUsed and ms_numModelsRequested.
constexpr uintptr_t kStreamingMemoryUsed = 0x8E4CB4;
constexpr uintptr_t kNumModelsRequested = 0x8E4CB8;
// CPhysical damage proofs and CPed::m_fHealth, for the camera test's player.
constexpr size_t kProfileProofByte = 0x42;
constexpr uint8_t kProfileDamageProofs = 0xFC;
constexpr size_t kProfilePedHealth = 0x540;
inline constexpr core::PatternSite kProfileVerticalLine = {
    "CWorld::ProcessVerticalLine", 0x5674E0, "83 EC 2C 90 90 90 90 E9 ?? ?? ?? ??"};

// CIplStore::RemoveIplAndIgnore(int32 slot), which the script command
// REMOVE_IPL calls after FindIplSlot (0x46B70F, 0x46B715); a Hoodlum jump.
inline constexpr core::PatternSite kRemoveIplAndIgnore = {"CIplStore::RemoveIplAndIgnore",
                                                          0x405890, "E9 ?? ?? ?? ??"};
// The IPL groups of the story's road barriers: barriers1 closes the roads out
// of Los Santos, barriers2 those of San Fierro and Red County, until the main
// script removes them.
inline constexpr const char* kRoadBarrierIpls[] = {"barriers1", "barriers2"};

struct ProfileColPoint {
    float position[3];
    float pointPadding;
    float normal[3];
    float normalPadding;
    uint8_t surfaces[8];
    float depth;
};
static_assert(sizeof(ProfileColPoint) == 0x2C);
// CRenderer::ms_nNoOfVisibleLods and ms_nNoOfVisibleEntities.
constexpr uintptr_t kVisibleLods = 0xB76840;
constexpr uintptr_t kVisibleEntities = 0xB76844;

// IDirect3DDevice9 vtable slots: DrawPrimitive, DrawIndexedPrimitive,
// DrawPrimitiveUP and DrawIndexedPrimitiveUP.
constexpr size_t kDeviceDrawPrimitive = 81;
constexpr size_t kDeviceDrawIndexedPrimitive = 82;
constexpr size_t kDeviceDrawPrimitiveUp = 83;
constexpr size_t kDeviceDrawIndexedPrimitiveUp = 84;
// IDirect3DDevice9::Reset(D3DPRESENT_PARAMETERS*).
constexpr size_t kDeviceReset = 16;

}  // namespace game
