#pragma once

#include "core/patch.h"
#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

// Level loading, streaming and model-limit addresses of GTA San Andreas 1.0
// US (companion of game/addresses.h). Each pattern's first form is the
// original entry; "E9 ?? ?? ?? ??" accepts the jump of a Hoodlum-relocated
// entry or of a plugin loaded earlier, which MinHook chains through.
namespace game {

using core::PatternSite;

// LoadLevel's path copy starts 64 bytes below its saved return address.
// LoadLine replaces CR/LF with spaces; retain room for both and the NUL.
constexpr size_t kLevelPathBufferBytes = 64;
constexpr size_t kLevelPathEndingBytes = 2;

// CFileLoader::LoadLevel(const char*): sub esp,44h; push ebx..edi
inline constexpr PatternSite kLoadLevel = {"CFileLoader::LoadLevel", 0x5B9030,
                                           "83 EC 44 53 55 56 57|E9 ?? ?? ?? ??"};
// CFileLoader::LoadObjectTypes(const char*): sub esp,110h
inline constexpr PatternSite kLoadObjectTypes = {"CFileLoader::LoadObjectTypes", 0x5B8400,
                                                 "81 EC 10 01 00 00 53|E9 ?? ?? ?? ??"};
// The per-line IDE loaders, each int32(const char* line) returning the ID.
inline constexpr PatternSite kLoadObject = {"CFileLoader::LoadObject", 0x5B3C60,
                                            "83 EC 48 56 8B 74 24 50|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kLoadTimeObject = {"CFileLoader::LoadTimeObject", 0x5B3DE0,
                                                "83 EC 50 56 8B 74 24 58|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kLoadWeaponObject = {"CFileLoader::LoadWeaponObject", 0x5B3FB0,
                                                  "83 EC 4C 56 8D 44 24 08|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kLoadClumpObject = {"CFileLoader::LoadClumpObject", 0x5B4040,
                                                 "83 EC 34 8D 44 24 1C 50|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kLoadAnimatedClumpObject = {
    "CFileLoader::LoadAnimatedClumpObject", 0x5B40C0, "83 EC 4C A1 ?? ?? ?? ??|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kLoadVehicleObject = {"CFileLoader::LoadVehicleObject", 0x5B6F30,
                                                   "81 EC A8 00 00 00 55 56|E9 ?? ?? ?? ??"};
// LoadVehicleObject's dedicated f_heli comparison writes ordinary heli (3)
// instead of the fake helicopter (7); the ordinary heli branch is separate.
inline constexpr auto kFakeHeliType = core::Site(
    "LoadVehicleObject: f_heli type", 0x5B718F,
    "\xBF\xC0\x97\x86\x00\x8D\x74\x24\x18\xB9\x07\x00\x00\x00"
    "\x33\xD2\xF3\xA6\x75\x0C\xC7\x45\x3C\x03\x00\x00\x00");
inline constexpr auto kCorrectFakeHeliType = core::Site(
    "LoadVehicleObject: corrected f_heli type", 0x5B718F,
    "\xBF\xC0\x97\x86\x00\x8D\x74\x24\x18\xB9\x07\x00\x00\x00"
    "\x33\xD2\xF3\xA6\x75\x0C\xC7\x45\x3C\x07\x00\x00\x00");
constexpr size_t kFakeHeliTypeOperand = 23;
inline constexpr PatternSite kLoadPedObject = {"CFileLoader::LoadPedObject", 0x5B7420,
                                               "81 EC 28 01 00 00 53 55|E9 ?? ?? ?? ??"};
// CFileLoader::MatchAllModelStrings(): the first step of the one-time block
// LoadLevel runs at the first IPL line, before CStreaming::Init2.
inline constexpr PatternSite kMatchAllModelStrings = {
    "CFileLoader::MatchAllModelStrings", 0x5B57C0, "68 ?? ?? ?? ?? 68 ?? ?? ?? ??|E9 ?? ?? ?? ??"};
// CStreaming::LoadCdDirectory(): or eax,-1; mov [ms_imageOffsets],eax. Its
// only caller is CStreaming::Init2, which sizes the streaming buffer next.
inline constexpr PatternSite kLoadCdDirectory = {"CStreaming::LoadCdDirectory", 0x5B82C0,
                                                 "83 C8 FF A3 90 4C 8E 00|E9 ?? ?? ?? ??"};
// CStreaming::InitImageList(): clears CStreaming::ms_files and adds
// MODELS\GTA3.IMG and MODELS\GTA_INT.IMG, which opens both archives. Runs
// in CGame::Init1, before LoadLevel. mov eax,8E4904h
inline constexpr PatternSite kInitImageList = {"CStreaming::InitImageList", 0x4083C0,
                                               "B8 04 49 8E 00 EB 09|E9 ?? ?? ?? ??"};
// CdStreamRead(int32 channel, void* buffer, uint32 position, int32 sectors):
// a jump into the relocated Hoodlum body.
inline constexpr PatternSite kCdStreamRead = {"CdStreamRead", 0x406A20, "E9 ?? ?? ?? ??"};

// CModelInfo::Add*Model(int32 id): the entries the per-line loaders call.
// Other plugins (Open Limit Adjuster) take these entries over, some only
// after the game has started, so the plugin hooks the eight calls instead:
// call Add*Model, verified with their rel32 to the vanilla entry.
constexpr uintptr_t kAddAtomicModel = 0x4C6620;
constexpr uintptr_t kAddDamageAtomicModel = 0x4C6650;
constexpr uintptr_t kAddTimeModel = 0x4C66B0;
constexpr uintptr_t kAddWeaponModel = 0x4C6710;
constexpr uintptr_t kAddClumpModel = 0x4C6740;
constexpr uintptr_t kAddVehicleModel = 0x4C6770;
constexpr uintptr_t kAddPedModel = 0x4C67A0;
// In LoadObject (damageable, then plain), LoadTimeObject, LoadWeaponObject,
// LoadClumpObject, LoadAnimatedClumpObject, LoadVehicleObject, LoadPedObject.
inline constexpr core::CodeSite kAddDamageAtomicModelCall =
    core::Site("LoadObject: call AddDamageAtomicModel", 0x5B3D8E, "\xE8\xBD\x28\xF1\xFF");
inline constexpr core::CodeSite kAddAtomicModelCall =
    core::Site("LoadObject: call AddAtomicModel", 0x5B3D9A, "\xE8\x81\x28\xF1\xFF");
inline constexpr core::CodeSite kAddTimeModelCall =
    core::Site("LoadTimeObject: call AddTimeModel", 0x5B3F32, "\xE8\x79\x27\xF1\xFF");
inline constexpr core::CodeSite kAddWeaponModelCall =
    core::Site("LoadWeaponObject: call AddWeaponModel", 0x5B3FE6, "\xE8\x25\x27\xF1\xFF");
inline constexpr core::CodeSite kAddClumpModelCall =
    core::Site("LoadClumpObject: call AddClumpModel", 0x5B407E, "\xE8\xBD\x26\xF1\xFF");
inline constexpr core::CodeSite kAddAnimatedClumpModelCall =
    core::Site("LoadAnimatedClumpObject: call AddClumpModel", 0x5B413B, "\xE8\x00\x26\xF1\xFF");
inline constexpr core::CodeSite kAddVehicleModelCall =
    core::Site("LoadVehicleObject: call AddVehicleModel", 0x5B6FD1, "\xE8\x9A\xF7\xF0\xFF");
inline constexpr core::CodeSite kAddPedModelCall =
    core::Site("LoadPedObject: call AddPedModel", 0x5B74A7, "\xE8\xF4\xF2\xF0\xFF");
// Model info constructors (__thiscall, return this), the targets the
// stores' static initialisers pass to the vector constructor, and the sizes
// of the classes.
inline constexpr PatternSite kAtomicModelInfoCtor = {"CAtomicModelInfo::CAtomicModelInfo",
                                                     0x4C5540, "56 8B F1 E8|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kDamageAtomicModelInfoCtor = {
    "CDamageAtomicModelInfo::CDamageAtomicModelInfo", 0x4C55A0, "56 8B F1 E8|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kTimeModelInfoCtor = {"CTimeModelInfo::CTimeModelInfo", 0x4C5640,
                                                   "56 8B F1 E8|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kWeaponModelInfoCtor = {"CWeaponModelInfo::CWeaponModelInfo",
                                                     0x4C5760, "56 8B F1 E8|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kClumpModelInfoCtor = {"CClumpModelInfo::CClumpModelInfo", 0x4C56F0,
                                                    "56 8B F1 E8|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kVehicleModelInfoCtor = {"CVehicleModelInfo::CVehicleModelInfo",
                                                      0x4C75E0, "56 57 8B F1 E8|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kPedModelInfoCtor = {"CPedModelInfo::CPedModelInfo", 0x4C57A0,
                                                  "56 8B F1 E8|E9 ?? ?? ?? ??"};
constexpr size_t kAtomicModelInfoSize = 0x20;
constexpr size_t kDamageAtomicModelInfoSize = 0x24;
constexpr size_t kTimeModelInfoSize = 0x24;
constexpr size_t kWeaponModelInfoSize = 0x28;
constexpr size_t kClumpModelInfoSize = 0x24;
constexpr size_t kVehicleModelInfoSize = 0x308;
constexpr size_t kPedModelInfoSize = 0x44;
// CBaseModelInfo vtable slots of Init() and Shutdown().
constexpr size_t kModelInfoInit = 0x18;
constexpr size_t kModelInfoShutdown = 0x1C;
// CModelInfo::ShutDown(): shuts down the model infos of every store, while
// RenderWare's plugin pools still exist (mov eax,[atomic store count]).
inline constexpr PatternSite kModelInfoShutDown = {"CModelInfo::ShutDown", 0x4C63E0,
                                                  "A1 ?? ?? ?? ?? 53 55 56|E9 ?? ?? ?? ??"};

// Name registration, as CStreaming::LoadCdDirectory(name, img) calls it.
inline constexpr PatternSite kFindTxdSlot = {"CTxdStore::FindTxdSlot", 0x731850,
                                             "8B 44 24 04 53 55 56 57|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kAddTxdSlot = {"CTxdStore::AddTxdSlot", 0x731C80,
                                            "8B 0D 0C 80 C8 00 56|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kAssignRemapTxd = {"CVehicleModelInfo::AssignRemapTxd", 0x4C9360,
                                                "83 EC 18 56 57 8B 7C 24 24|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kFindIplSlot = {"CIplStore::FindIplSlot", 0x404AC0,
                                             "8B 0D B0 3F 8E 00 8B 41 08|E9 ?? ?? ?? ??"};
inline constexpr PatternSite kAddIplSlot = {"CIplStore::AddIplSlot", 0x405AC0, "E9 ?? ?? ?? ??"};
// CColStore::AddColSlot(const char*): a COL slot has no name afterwards (the
// game's FindColSlot always fails), so the hook records it.
inline constexpr PatternSite kAddColSlot = {"CColStore::AddColSlot", 0x411140, "E9 ?? ?? ?? ??"};
// CColStore::LoadAllBoundingBoxes(): LoadLevel's one-time setup streams every
// COL slot in once, after CStreaming::Init2 and before the IPL files: each
// entry gives its model a collision model tagged with the slot, and the IPL
// instances of those models then make up the slot's area. call
// CColAccel::isCacheLoading; test al,al; je.
inline constexpr PatternSite kLoadAllBoundingBoxes = {
    "CColStore::LoadAllBoundingBoxes", 0x4113D0, "E8 ?? ?? ?? ?? 84 C0 74 05|E9 ?? ?? ?? ??"};
// CColStore::ms_pColPool: CPool<ColDef>, ColDef* objects, uint8* byte map
// (bit 7 set for a free slot), int32 size.
constexpr uintptr_t kColPool = 0x965560;
constexpr size_t kPoolByteMap = 0x04;
constexpr size_t kPoolSize = 0x08;
constexpr uint8_t kPoolFreeBit = 0x80;
inline constexpr PatternSite kRegisterRecordingFile = {
    "CVehicleRecording::RegisterRecordingFile", 0x459F80, "E9 ?? ?? ?? ??"};
// CStreamedScripts::RegisterScript(const char*), __thiscall on StreamedScripts.
inline constexpr PatternSite kRegisterScript = {"CStreamedScripts::RegisterScript", 0x4706C0,
                                                "E9 ?? ?? ?? ??"};
constexpr uintptr_t kStreamedScripts = 0xA47B60;

// CStreaming::ms_aInfoForModel: CStreamingInfo[26316] of 0x14 bytes: int16
// next, prev and m_NextIndexOnCd, uint8 flags and m_ImgID, uint32 CD offset
// and size in 2048-byte sectors, uint8 load state.
constexpr uintptr_t kStreamingInfo = 0x8E4CC0;
constexpr size_t kStreamingInfoSize = 0x14;
constexpr int32_t kStreamingInfoCount = 26316;
constexpr size_t kInfoNextOnCd = 0x04;
constexpr size_t kInfoFlags = 0x06;
constexpr size_t kInfoImage = 0x07;
constexpr size_t kInfoCdPosition = 0x08;
constexpr size_t kInfoCdSize = 0x0C;
// CStreamingInfo::m_nLoadState at 0x10: 3 while the CdStream thread reads
// the resource, 4 between the halves of a large file.
constexpr size_t kInfoLoadState = 0x10;
constexpr uint8_t kLoadStateReading = 3;
constexpr uint8_t kLoadStateFinishing = 4;
// Resource ID ranges (constants.h): TXD, COL, IPL, DAT, IFP, RRR, SCM.
constexpr int32_t kTxdBase = 20000;
constexpr int32_t kColBase = 25000;
constexpr int32_t kIplBase = 25255;
constexpr int32_t kDatBase = 25511;
constexpr int32_t kIfpBase = 25575;
constexpr int32_t kRrrBase = 25755;
constexpr int32_t kScmBase = 26230;
// CStreaming::ms_files[8] of 0x30 bytes: char Name[40], bool IsNotPlayerImg
// at 0x28, stream handle (file index << 24) at 0x2C.
constexpr uintptr_t kStreamingFiles = 0x8E48D8;
constexpr size_t kStreamingFileSize = 0x30;
constexpr size_t kStreamingFileCount = 8;
constexpr size_t kStreamingFileNotPlayer = 0x28;
constexpr size_t kStreamingFileHandle = 0x2C;
// CStreaming::ms_streamingBufferSize: the largest entry in sectors; Init2
// allocates the buffer from it after LoadCdDirectory returns.
constexpr uintptr_t kStreamingBufferSize = 0x8E4CA8;
// CStreaming::ms_channel[2] of 0x98 bytes, int32 modelIds[16] first.
constexpr uintptr_t kStreamingChannels = 0x8E4A60;
constexpr size_t kStreamingChannelSize = 0x98;
constexpr size_t kChannelModelCount = 16;

// CdStream: gStreamFileHandles[32], the file flags CdStreamOpen uses and the
// CdStream array (0x30 bytes each: uint32 sectors to read at 4, bool bInUse
// at 0xE).
constexpr uintptr_t kStreamFileHandles = 0x8E4010;
constexpr size_t kStreamFileHandleCount = 32;
constexpr uintptr_t kStreamFileCreateFlags = 0x8E3FE0;
constexpr uintptr_t kCdStreams = 0x8E3FFC;
constexpr size_t kCdStreamSize = 0x30;
constexpr size_t kCdStreamSectorsToRead = 0x04;
constexpr size_t kCdStreamInUse = 0x0E;
constexpr uint32_t kCdStreamFileShift = 24;
constexpr uint32_t kSectorSize = 2048;
// CdStreamInit, called by CGame::InitialiseOnceBeforeRW before RenderWare
// starts: push offset "MODELS\GTA3.IMG"; mov [gCdStreams],eax; call
// CdStreamOpen, the file it then reads one sector of to decide whether
// streaming reads overlapped. The call's rel32 is at +11.
inline constexpr auto kStreamProbeOpen = core::Site(
    "CdStreamInit probe", 0x406C2A,
    "\x68\xF4\x8A\x85\x00\xA3\xFC\x3F\x8E\x00\xE8\x77\xFB\xFF\xFF");
constexpr size_t kStreamProbeCallOperand = 11;
// CdStreamOpen(const char* path), __cdecl: opens an image file for streaming
// and returns its handle index; a jump into the relocated Hoodlum body.
inline constexpr PatternSite kCdStreamOpen = {"CdStreamOpen", 0x4067B0, "E9 ?? ?? ?? ??"};
// gOverlappedIO: 0 after a failed probe, which also clears FILE_FLAG_OVERLAPPED
// in the CdStreamOpen flags.
constexpr uintptr_t kOverlappedIo = 0x8E3FE8;

// ValidateVersion(), the first call of CGame::InitialiseRenderWare: decodes
// "grandtheftauto3Version 1.0" from every 100th byte of models\coll\peds.col
// and copies the part after "grandtheftauto3" into the version text; when
// the file is missing it shows "Invalid version" and hangs. sub esp,80h;
// push ebx; push edi.
inline constexpr PatternSite kValidateVersion = {"ValidateVersion", 0x5BA060,
                                                 "81 EC 80 00 00 00 53 57|E9 ?? ?? ?? ??"};
// The version text ValidateVersion fills: char[64].
constexpr uintptr_t kVersionText = 0xB72C28;
constexpr size_t kVersionTextSize = 64;

// gGameState value GAME_STATE_LOADING_STARTED: CGame::Initialise runs, and
// with it LoadLevel and LoadCdDirectory, once per process.
constexpr int32_t kGameStateLoadingStarted = 8;

}  // namespace game
