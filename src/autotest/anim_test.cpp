#include "autotest/anim_test.h"

#include "anim/load_hook.h"
#include "autotest/anim_dump.h"
#include "autotest/watchdog.h"
#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "game/addresses.h"
#include "game/anim_addresses.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/rw_api.h"
#include "game/rw_types.h"
#include "game/test_addresses.h"
#include "registry/content_scan.h"
#include "vfs/file_index.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace autotest {
namespace {

struct Vector {
    float x, y, z;
};

using FindPlayerCoorsFunction = Vector*(__cdecl*)(Vector*, int32_t);
using FindPlayerPedFunction = uint8_t*(__cdecl*)(int32_t);
using FirstAssociationFunction = uint8_t*(__cdecl*)(void*);
using LoadAnimFileFunction = void(__cdecl*)(game::RwStream*, bool, const char (*)[32]);
using GameFunction = void(__cdecl*)();

// anim\cuts.img: a VER2 archive of 32-byte entries (offset and size in
// sectors, then a 24-byte name).
constexpr wchar_t kCutsceneArchive[] = L"\\anim\\cuts.img";
constexpr char kCutsceneDirectory[] = "cutscene";
constexpr size_t kArchiveHeaderSize = 8;
constexpr size_t kArchiveEntrySize = 32;
constexpr size_t kArchiveNameOffset = 8;
constexpr size_t kArchiveNameSize = 24;

// Driven play after the blocks are tested, in milliseconds (the frame rate
// is not fixed), logged every second; the pad pattern
// repeats every kCycle frames: turn, walk, then sprint, with a jump in each
// half.
constexpr DWORD kSmokeMilliseconds = 20000;
constexpr DWORD kLogMilliseconds = 1000;
constexpr int32_t kCycle = 240;
constexpr int32_t kSprintFrom = 120;
constexpr int32_t kJumpEvery = 60;
constexpr int32_t kJumpFrames = 4;
constexpr int kMaxLoggedAnimations = 8;
constexpr int16_t kStickForward = -128;
constexpr int16_t kStickRight = 127;
// Each cycle starts with a turn, so the walk does not stay against a wall.
constexpr int32_t kTurnFrames = 30;
constexpr int16_t kButtonDown = 255;

int32_t g_frame = -1;
DWORD g_smokeStart = 0;
DWORD g_lastLog = 0;
bool g_canFindPlayer = false;

template <typename T>
T& At(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

// The IDs and blend amounts of the animations playing on the player.
std::string PlayerAnimations() {
    const uint8_t* ped = reinterpret_cast<FindPlayerPedFunction>(game::kFindPlayerPed.address)(-1);
    void* clump = ped ? At<void*>(reinterpret_cast<uintptr_t>(ped) + game::kEntityRwObject)
                      : nullptr;
    std::string text;
    const uint8_t* association =
        clump ? reinterpret_cast<FirstAssociationFunction>(
                    game::kClumpFirstAssociation.address)(clump)
              : nullptr;
    for (int count = 0; association && count < kMaxLoggedAnimations; ++count) {
        const auto base = reinterpret_cast<uintptr_t>(association);
        char entry[32];
        std::snprintf(entry, sizeof(entry), " %d(%.2f)",
                      At<int16_t>(base + game::kAssociationAnimationId),
                      At<float>(base + game::kAssociationBlendAmount));
        text += entry;
        const auto next = At<uintptr_t>(base + game::kAssociationLink);
        association = next ? reinterpret_cast<const uint8_t*>(next - game::kAssociationLink)
                           : nullptr;
    }
    return text.empty() ? " none" : text;
}

void LogPlayerPosition() {
    if (!g_canFindPlayer) {
        return;
    }
    Vector position = {};
    reinterpret_cast<FindPlayerCoorsFunction>(game::kFindPlayerCoors.address)(&position, -1);
    core::Log("autotest: frame %d player at %.2f %.2f %.2f, animations%s", g_frame, position.x,
              position.y, position.z, PlayerAnimations().c_str());
}

// Requests every registered block that is not loaded, one at a time, and
// releases it again; the load hook dumps each one.
void TestBlocks() {
    const int32_t count = At<int32_t>(game::kNumAnimBlocks);
    core::Log("autotest: %d animation blocks", count);
    for (int32_t index = 0; index < count; ++index) {
        const uintptr_t block = game::kAnimBlocks + index * game::kAnimBlockSize;
        const char* name = reinterpret_cast<const char*>(block);
        if (At<uint8_t>(block + game::kAnimBlockLoaded) != 0) {
            core::Log("autotest: block %s was already loaded", name);
            continue;
        }
        const DWORD start = GetTickCount();
        game::RequestModel(game::kIfpBase + index, game::kStreamingGameRequired);
        game::LoadAllRequestedModels(false);
        const bool loaded = At<uint8_t>(block + game::kAnimBlockLoaded) != 0;
        game::SetModelIsDeletable(game::kIfpBase + index);
        if (loaded && At<int16_t>(block + game::kAnimBlockReferences) == 0) {
            game::RemoveModel(game::kIfpBase + index);
        }
        core::Log("autotest: block %s %s in %lu ms", name, loaded ? "done" : "NOT LOADED",
                  GetTickCount() - start);
    }
}

bool ReadAt(HANDLE file, uint64_t offset, size_t size, std::vector<uint8_t>& bytes) {
    LARGE_INTEGER position;
    position.QuadPart = static_cast<LONGLONG>(offset);
    bytes.resize(size);
    DWORD read = 0;
    return SetFilePointerEx(file, position, nullptr, FILE_BEGIN) &&
           ReadFile(file, bytes.data(), static_cast<DWORD>(size), &read, nullptr) &&
           read == size;
}

// Loads one cutscene's animations the way CCutsceneMgr does (through the
// hooked CAnimManager::LoadAnimFile, compressed, as a block added last) and
// unloads them again; the load hook dumps the block.
void TestCutscene(const std::vector<uint8_t>& ifp, const std::string& name) {
    const int32_t blocks = At<int32_t>(game::kNumAnimBlocks);
    game::RwMemory memory = {ifp.data(), static_cast<uint32_t>(ifp.size())};
    game::RwStream* stream = game::RwStreamOpen(game::kStreamMemory, game::kStreamRead, &memory);
    if (!stream) {
        core::Log("autotest: cutscene %s: no stream", name.c_str());
        return;
    }
    reinterpret_cast<LoadAnimFileFunction>(game::kLoadAnimFile.address)(stream, true, nullptr);
    game::RwStreamClose(stream, &memory);
    const bool added = At<int32_t>(game::kNumAnimBlocks) > blocks;
    if (added) {
        reinterpret_cast<GameFunction>(game::kRemoveLastAnimFile.address)();
    }
    core::Log("autotest: cutscene %s %s", name.c_str(), added ? "done" : "added no block");
}

// Without anim\cuts.img: every cutscene/<name>/<name>.cut of the content,
// with the package the cutscene manager gets from the library anims/<name>.
void TestContentCutscenes() {
    const registry::Content* content = registry::ActiveContent();
    if (!content) {
        core::Log("autotest: no anim\\cuts.img and no content; cutscenes not tested");
        return;
    }
    for (const vfs::FileEntry* entry : content->files.LooseFilesUnder(kCutsceneDirectory)) {
        const size_t slash = entry->path.find_last_of('/');
        const size_t dot = entry->path.find_last_of('.');
        if (slash == std::string::npos || dot == std::string::npos || dot < slash ||
            _stricmp(entry->path.c_str() + dot, ".cut") != 0) {
            continue;
        }
        const std::string name = entry->path.substr(slash + 1, dot - slash - 1);
        std::vector<uint8_t> ifp;
        if (anim::BuildCutscenePackage(name.c_str(), ifp)) {
            TestCutscene(ifp, name);
        } else {
            core::Log("autotest: cutscene %s: no library builds", name.c_str());
        }
    }
}

void TestCutscenes() {
    if (!core::VerifyPattern(game::kRemoveLastAnimFile)) {
        return;
    }
    const std::wstring path = core::GameDirectory() + kCutsceneArchive;
    if (!core::FileExists(path)) {
        TestContentCutscenes();
        return;
    }
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
    std::vector<uint8_t> header;
    if (file == INVALID_HANDLE_VALUE || !ReadAt(file, 0, kArchiveHeaderSize, header)) {
        core::Log("autotest: cannot read anim\\cuts.img (error %lu)", GetLastError());
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
        }
        return;
    }
    uint32_t count = 0;
    std::memcpy(&count, header.data() + 4, sizeof(count));
    std::vector<uint8_t> directory;
    std::vector<uint8_t> ifp;
    if (!ReadAt(file, kArchiveHeaderSize, count * kArchiveEntrySize, directory)) {
        count = 0;
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* entry = directory.data() + i * kArchiveEntrySize;
        const char* text = reinterpret_cast<const char*>(entry + kArchiveNameOffset);
        const std::string name(text, strnlen(text, kArchiveNameSize));
        const size_t dot = name.find_last_of('.');
        if (dot == std::string::npos || _stricmp(name.c_str() + dot, ".ifp") != 0) {
            continue;
        }
        uint32_t offset = 0;
        uint16_t sectors = 0;
        std::memcpy(&offset, entry, sizeof(offset));
        std::memcpy(&sectors, entry + 4, sizeof(sectors));
        if (ReadAt(file, static_cast<uint64_t>(offset) * game::kSectorSize,
                   static_cast<size_t>(sectors) * game::kSectorSize, ifp)) {
            TestCutscene(ifp, name.substr(0, dot));
        } else {
            core::Log("autotest: cannot read cutscene %s", name.c_str());
        }
    }
    CloseHandle(file);
}
}  // namespace

void StartAnimationTest() {
    anim::SetLoadObserver(&DumpAnimationBlock);
}

bool RunAnimationTestFrame() {
    ++g_frame;
    if (g_frame == 0) {
        StopWatchdog();
        g_canFindPlayer = core::VerifyPattern(game::kFindPlayerCoors) &&
                          core::VerifyPattern(game::kFindPlayerPed) &&
                          core::VerifyPattern(game::kClumpFirstAssociation);
        TestBlocks();
        TestCutscenes();
        core::Log("autotest: smoke test for %lu ms", kSmokeMilliseconds);
        LogPlayerPosition();
        g_smokeStart = GetTickCount();
        g_lastLog = g_smokeStart;
        return false;
    }
    const DWORD now = GetTickCount();
    if (now - g_lastLog >= kLogMilliseconds) {
        LogPlayerPosition();
        g_lastLog = now;
    }
    return now - g_smokeStart >= kSmokeMilliseconds;
}

void DriveAnimationTestPad() {
    if (g_frame < 0) {
        return;
    }
    const int32_t phase = g_frame % kCycle;
    const uintptr_t pad = game::kPlayerPad;
    At<int16_t>(pad + game::kPadLeftStickX) = phase < kTurnFrames ? kStickRight : 0;
    At<int16_t>(pad + game::kPadLeftStickY) = kStickForward;
    At<int16_t>(pad + game::kPadButtonCross) = phase >= kSprintFrom ? kButtonDown : 0;
    At<int16_t>(pad + game::kPadButtonSquare) = phase % kJumpEvery < kJumpFrames ? kButtonDown : 0;
}

}  // namespace autotest
