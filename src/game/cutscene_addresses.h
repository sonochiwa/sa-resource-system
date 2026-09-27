#pragma once

#include "core/patch.h"

#include <cstddef>
#include <cstdint>

// Cutscene manager and extra-objects directory addresses of GTA San Andreas
// 1.0 US (companion of game/addresses.h).
namespace game {

using core::Site;

// CCutsceneMgr reads its files from anim\cuts.img through its own directory
// and file handles. Each call below is redirected; the bytes are the call
// with its rel32 to the vanilla target, which the redirect keeps calling
// when the content does not provide the file.
//
// CCutsceneMgr::LoadCutsceneData (0x4D5E80): ms_pCutsceneDir->ReadDirFile("ANIM\\CUTS.IMG")
// when the directory is empty.
inline constexpr auto kLoadDataReadDirCall =
    Site("LoadCutsceneData: call CDirectory::ReadDirFile", 0x4D5EBE, "\xE8\x8D\xC4\x05\x00");
// CCutsceneMgr::LoadCutsceneData_overlay (0x5B13F0): Clear, then ReadDirFile.
inline constexpr auto kOverlayReadDirCall =
    Site("LoadCutsceneData_overlay: call CDirectory::ReadDirFile", 0x5B1428,
         "\xE8\x23\x0F\xF8\xFF");
// CCutsceneMgr::LoadCutsceneData_preload (0x5B05A0), reading "<name>.CUT":
// FindItem, then RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, "ANIM\\CUTS.IMG"),
// RwStreamSkip to the offset, RwStreamRead of the whole sectors into a buffer
// of that size, RwStreamClose.
inline constexpr auto kCutFindCall =
    Site("LoadCutsceneData_preload: call CDirectory::FindItem", 0x5B07B1, "\xE8\xEA\x1C\xF8\xFF");
inline constexpr auto kCutOpenCall =
    Site("LoadCutsceneData_preload: call RwStreamOpen", 0x5B07E9, "\xE8\x02\xC7\x23\x00");
inline constexpr auto kCutCloseCall =
    Site("LoadCutsceneData_preload: call RwStreamClose", 0x5B0809, "\xE8\x12\xC6\x23\x00");
// CCutsceneMgr::LoadCutsceneData_postload (0x5AFBC0), "<name>.IFP": RwStreamOpen of
// cuts.img first, then FindItem; when found RwStreamSkip and
// CAnimManager::LoadAnimFile(stream, true, ms_aUncompressedCutsceneAnims);
// RwStreamClose always.
inline constexpr auto kIfpOpenCall =
    Site("LoadCutsceneData_postload: call RwStreamOpen", 0x5AFBEF, "\xE8\xFC\xD2\x23\x00");
inline constexpr auto kIfpFindCall =
    Site("LoadCutsceneData_postload: call CDirectory::FindItem (IFP)", 0x5AFC22,
         "\xE8\x79\x28\xF8\xFF");
inline constexpr auto kIfpCloseCall =
    Site("LoadCutsceneData_postload: call RwStreamClose", 0x5AFC8E, "\xE8\x8D\xD1\x23\x00");
// The same function, "<name>.DAT": CFileMgr::OpenFile("ANIM\\CUTS.IMG", "rb")
// first, then FindItem; when found CFileMgr::Seek and
// TheCamera.LoadPathSplines(file), which reads it line by line;
// CFileMgr::CloseFile always.
inline constexpr auto kDatOpenCall =
    Site("LoadCutsceneData_postload: call CFileMgr::OpenFile", 0x5AFC9D, "\xE8\x5E\x8C\xF8\xFF");
inline constexpr auto kDatFindCall =
    Site("LoadCutsceneData_postload: call CDirectory::FindItem (DAT)", 0x5AFCD0,
         "\xE8\xCB\x27\xF8\xFF");
inline constexpr auto kDatCloseCall =
    Site("LoadCutsceneData_postload: call CFileMgr::CloseFile", 0x5AFD12, "\xE8\xB9\x8C\xF8\xFF");

// SetPipelineID(RpAtomic*, uint32): stores the Pipeline Set plugin value
// (0x253F2F3) that the atomic stream reader sets from a DFF.
// mov eax,[esp+8]; mov ecx,[esp+4]; mov edx,[gPipelinePluginOffset]
inline constexpr auto kSetPipelineId =
    Site("SetPipelineID", 0x72FC50, "\x8B\x44\x24\x08\x8B\x4C\x24\x04\x8B\x15\x80\x60\x8D\x00");

// CCutsceneMgr::ms_cutsceneName (char[8]), set by LoadCutsceneData_overlay
// before the files are read.
constexpr uintptr_t kCutsceneName = 0xBC3F0C;
constexpr size_t kCutsceneNameSize = 8;
// CStreaming::ms_pExtraObjectsDir: the CDirectory of IMG DFFs without a
// model info, which CStreaming::RequestSpecialModel (0x409D10) searches by
// name. An entry's offset carries the ms_files slot in its top byte.
constexpr uintptr_t kExtraObjectsDirectory = 0x8E48D0;
constexpr uint32_t kDirectoryImageShift = 24;
// CDirectory: DirectoryInfo* entries, uint32 capacity, uint32 count, bool
// owns entries; DirectoryInfo: uint32 offset, uint16 size, uint16 archive
// size, char name[24].
constexpr size_t kDirectoryEntries = 0x0;
constexpr size_t kDirectoryCapacity = 0x4;
constexpr size_t kDirectoryCount = 0x8;
constexpr size_t kDirectoryOwnsEntries = 0xC;
constexpr size_t kDirectoryNameSize = 24;
// The cutscene object slots CCutsceneMgr loads models into by name
// (MODEL_CUTOBJ01..20) and the special character slots (290..299).
constexpr int32_t kFirstCutsceneObject = 300;
constexpr int32_t kCutsceneObjectSlots = 20;
constexpr int32_t kFirstSpecialCharacter = 290;

// Debug autotest only; verified when the cutscene test starts.
// CCutsceneMgr::LoadCutsceneData(const char*): push esi; push -1; call FindPlayerPed.
inline constexpr auto kLoadCutsceneData =
    Site("CCutsceneMgr::LoadCutsceneData", 0x4D5E80, "\x56\x6A\xFF\xE8\x88\x83\x09\x00");
// CCutsceneMgr::StartCutscene(): mov al,[dataFileLoaded]; test al,al.
inline constexpr auto kStartCutscene =
    Site("CCutsceneMgr::StartCutscene", 0x5B1460, "\xA0\x06\x40\xBC\x00\x84\xC0");
// CCutsceneMgr::DeleteCutsceneData(): call DeleteCutsceneData_overlay; push 1.
inline constexpr auto kDeleteCutsceneData =
    Site("CCutsceneMgr::DeleteCutsceneData", 0x4D5ED0, "\xE8\x8B\x9E\x0D\x00\x6A\x01");
// CStreaming::RequestSpecialModel(int32 id, const char* name, int32 flags):
// sub esp,8; push ebx; mov ebx,[esp+10h]; push ebp.
inline constexpr auto kRequestSpecialModel =
    Site("CStreaming::RequestSpecialModel", 0x409D10, "\x83\xEC\x08\x53\x8B\x5C\x24\x10\x55");
// GetPipelineID(RpAtomic*): mov eax,[esp+4]; mov ecx,[gPipelinePluginOffset].
inline constexpr auto kGetPipelineId =
    Site("GetPipelineID", 0x72FC40, "\x8B\x44\x24\x04\x8B\x0D\x80\x60\x8D\x00");
// CTheScripts::Process(): mov al,[...]; sub esp,10h. Skipped while the test
// drives the cutscene manager, so the opening mission's script does not.
inline constexpr auto kScriptsProcess =
    Site("CTheScripts::Process", 0x46A000, "\xA0\x88\x30\xA4\x00\x83\xEC\x10");

// CCutsceneMgr state: ms_cutsceneLoadStatus (0 not loaded, 1 loading, 2
// loaded), ms_animLoaded, ms_running, dataFileLoaded, ms_cutsceneTimerS.
constexpr uintptr_t kCutsceneLoadStatus = 0xB5F84C;
constexpr int32_t kCutsceneLoaded = 2;
constexpr uintptr_t kCutsceneAnimLoaded = 0xB5F850;
constexpr uintptr_t kCutsceneRunning = 0xB5F851;
constexpr uintptr_t kCutsceneDataFileLoaded = 0xBC4006;
constexpr uintptr_t kCutsceneTimer = 0xBC3F08;
// The parsed definition: ms_cutsceneOffset (CVector); ms_numLoadObjectNames,
// ms_cLoadObjectName and ms_cLoadAnimName (char[50][32]), ms_iModelIndex
// (int32[50]), ms_bRepeatObject (bool[50]); ms_numCutsceneObjs.
constexpr uintptr_t kCutsceneOffset = 0xBC4034;
constexpr uintptr_t kCutsceneLoadObjectCount = 0xBC3FE8;
constexpr uintptr_t kCutsceneLoadObjectNames = 0xBC38C8;
constexpr uintptr_t kCutsceneLoadAnimNames = 0xBC3288;
constexpr uintptr_t kCutsceneModelIndices = 0xBC31C0;
constexpr uintptr_t kCutsceneRepeatObject = 0xBC2A34;
constexpr uintptr_t kCutsceneCreatedObjects = 0xBC3FE4;
constexpr size_t kCutsceneNameLength = 32;
// Text: ms_numTextOutput, ms_cTextOutput (char[64][8]), ms_iTextStartTime and
// ms_iTextDuration (int32[64]).
constexpr uintptr_t kCutsceneTextCount = 0xBC3FEC;
constexpr uintptr_t kCutsceneTextKeys = 0xBC2FC0;
constexpr uintptr_t kCutsceneTextStarts = 0xBC2EC0;
constexpr uintptr_t kCutsceneTextDurations = 0xBC2DC0;
constexpr size_t kCutsceneTextKeyLength = 8;
// ms_numUncompressedCutsceneAnims and ms_aUncompressedCutsceneAnims
// (char[8][32]); ms_numAttachObjectToBones and ms_iAttachObjectToBone (three
// int32 each); ms_iNumHiddenEntities and ms_crToHideItems (CVector and
// char[32], 0x2C bytes); ms_iNumParticleEffects and ms_pParticleEffects
// (0x6C bytes: name[32], FxSystem*, start, end, object, part[32], position,
// direction).
constexpr uintptr_t kCutsceneUncompressedCount = 0xBC3FF4;
constexpr uintptr_t kCutsceneUncompressedNames = 0xBC2CC0;
constexpr uintptr_t kCutsceneAttachCount = 0xBC2A30;
constexpr uintptr_t kCutsceneAttachments = 0xBC2A68;
constexpr uintptr_t kCutsceneHiddenCount = 0xBC3FF8;
constexpr uintptr_t kCutsceneHiddenItems = 0xBC20D0;
constexpr size_t kCutsceneHiddenItemSize = 0x2C;
constexpr uintptr_t kCutsceneEffectCount = 0xBC3FFC;
constexpr uintptr_t kCutsceneEffects = 0xBC1D70;
constexpr size_t kCutsceneEffectSize = 0x6C;
// TheCamera and its cutscene camera paths m_arrPathArray[4] at 0x960
// (released by CCamera::DeleteCutSceneCamDataMemory 0x5B24A0): each a float
// array whose first element is the count read from the .dat; the position
// and target paths hold 4 floats per count, the others 10. The camera's
// CMatrix* at 0x14, position at 0x30 of the matrix.
constexpr uintptr_t kTheCamera = 0xB6F028;
constexpr size_t kCameraPathArrays = 0x960;
constexpr size_t kCameraPathCount = 4;
constexpr size_t kPlaceableMatrix = 0x14;
constexpr size_t kMatrixPosition = 0x30;
}  // namespace game
