#include "autotest/plain_file_test.h"

#include "autotest/audit_state.h"
#include "autotest/save_start.h"
#include "core/file.h"
#include "core/hook.h"
#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "core/patch.h"
#include "registry/content_scan.h"
#include "game/addresses.h"
#include "game/debug_addresses.h"
#include "game/frontend.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "game/plain_file_test_addresses.h"
#include "game/test_addresses.h"

#include <windows.h>

#include <algorithm>
#include <cwchar>
#include <cstring>
#include <iterator>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace autotest {
namespace {

using GameFunction = void(__cdecl*)();
GameFunction g_pads = nullptr;
GameFunction g_process = nullptr;
DWORD g_started = 0;
int32_t g_recordings = 0;
int32_t g_scripts = 0;
int32_t g_slot = 0;
unsigned g_pass = 0;
unsigned g_requested[2] = {};
bool g_scriptPhase = false;
bool g_done = false;

game::PlainRecording* Recordings() {
    return reinterpret_cast<game::PlainRecording*>(game::kPlainRecordingTable);
}

game::PlainScripts& Scripts() {
    return *reinterpret_cast<game::PlainScripts*>(game::kStreamedScripts);
}

std::map<int32_t, std::wstring>& RecordingSources() {
    static std::map<int32_t, std::wstring> sources;
    return sources;
}

bool FindRecordingSources() {
    const std::wstring directory = core::GameDirectory() + L"\\content\\recordings";
    auto& sources = RecordingSources();
    for (const auto& name : core::ListFiles(directory, L"*.rrr")) {
        constexpr size_t prefixLength = 6;
        if (name.size() <= prefixLength || _wcsnicmp(name.c_str(), L"carrec", prefixLength)) {
            return false;
        }
        wchar_t* end = nullptr;
        const long number = std::wcstol(name.c_str() + prefixLength, &end, 10);
        if (end == name.c_str() + prefixLength || _wcsicmp(end, L".rrr") || number < 0 ||
            number > std::numeric_limits<int32_t>::max() ||
            !sources.emplace(static_cast<int32_t>(number), directory + L"\\" + name).second) {
            return false;
        }
    }
    return sources.size() == static_cast<size_t>(g_recordings);
}

void Finish(const char* reason) {
    g_done = true;
    core::Log("plain files: %s", reason);
    game::RequestQuit();
}

uint32_t FrameTime(const std::vector<uint8_t>& bytes, size_t frame) {
    uint32_t time = 0;
    std::memcpy(&time, bytes.data() + frame * sizeof(game::PlainRecordingFrame), sizeof(time));
    return time;
}

// CVehicleRecording::Load prunes the zero-filled sector tail, then its
// SmoothRecording replaces each interior timestamp sequentially. The verified
// Hoodlum loop starts at frame 2 (ESI = base + two frames), unlike the later
// starting index in gta-reversed. All other bytes must remain exact.
void NativeRecordingTimes(std::vector<uint8_t>& bytes) {
    size_t frames = bytes.size() / sizeof(game::PlainRecordingFrame);
    for (size_t i = 1; i < frames; ++i) {
        if (!FrameTime(bytes, i)) {
            frames = i;
            break;
        }
    }
    bytes.resize(frames * sizeof(game::PlainRecordingFrame));
    for (size_t i = 2; i < frames; ++i) {
        const uint32_t total = FrameTime(bytes, i) + FrameTime(bytes, i - 2);
        // The native x87 path halves the exact unsigned sum and truncates;
        // integer division also avoids an intervening float32 rounding.
        const uint32_t time = total / 2U;
        std::memcpy(bytes.data() + (i - 1) * sizeof(game::PlainRecordingFrame), &time,
                    sizeof(time));
    }
}

void LogMismatch(const uint8_t* data, int32_t bytes, const std::vector<uint8_t>& expected) {
    core::Log("plain files: expected bytes %zu native bytes %d", expected.size(), bytes);
    if (!data || bytes <= 0) {
        return;
    }
    const size_t length = std::min(static_cast<size_t>(bytes), expected.size());
    for (size_t i = 0; i < length; ++i) {
        if (data[i] != expected[i]) {
            core::Log("plain files: first difference byte %zu expected %02X native %02X", i,
                      static_cast<unsigned>(expected[i]), static_cast<unsigned>(data[i]));
            return;
        }
    }
}

bool CheckRecording() {
    auto& entry = Recordings()[g_slot];
    const int32_t number = entry.number;
    std::vector<uint8_t> expected;
    const auto source = RecordingSources().find(number);
    if (source == RecordingSources().end() ||
        !core::ReadWholeFile(source->second, expected) || expected.empty()) {
        core::Log("plain files: FAILED recording source slot %d number %d", g_slot, number);
        return false;
    }
    NativeRecordingTimes(expected);
    const bool wasLoaded = entry.data != nullptr;
    const int32_t model = game::kRrrBase + g_slot;
    if (!wasLoaded) {
        game::RequestModel(model, game::kStreamingGameRequired);
        game::LoadAllRequestedModels(false);
        ++g_requested[0];
    }
    const bool match = entry.data && entry.bytes > 0 &&
                       static_cast<size_t>(entry.bytes) == expected.size() &&
                       std::memcmp(entry.data, expected.data(), expected.size()) == 0;
    core::Log("plain files: %s recording pass %u slot %d number %d bytes %d existing %u",
              match ? "PASS" : "FAILED", g_pass, g_slot, number, entry.bytes,
              static_cast<unsigned>(wasLoaded));
    if (!match) {
        LogMismatch(entry.data, entry.bytes, expected);
    }
    if (!wasLoaded && entry.data && entry.users == 0) {
        game::SetModelIsDeletable(model);
        // Recordings own their frame allocation outside RemoveModel's type
        // switch. Their native owner frees it before removing the stream slot.
        using RemoveRecording = void(__cdecl*)(int32_t);
        reinterpret_cast<RemoveRecording>(game::kPlainRemoveRecording.address)(number);
    }
    if (!wasLoaded && entry.data) {
        core::Log("plain files: FAILED recording release slot %d users %d", g_slot,
                  static_cast<int>(entry.users));
    }
    return match && entry.number == number && (wasLoaded || !entry.data);
}

bool CheckScript() {
    auto& entry = Scripts().scripts[g_slot];
    const auto end = std::find(std::begin(entry.name), std::end(entry.name), '\0');
    const std::string name(entry.name, end);
    if (end == std::end(entry.name) || name.empty() ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") !=
            std::string::npos) {
        return false;
    }
    std::vector<uint8_t> expected;
    const std::wstring path = core::GameDirectory() + L"\\content\\scripts\\" +
                              core::Widen(name) + L".scm";
    if (!core::ReadWholeFile(path, expected) || entry.bytes <= 0 ||
        static_cast<size_t>(entry.bytes) > expected.size()) {
        core::Log("plain files: FAILED script source slot %d name %s", g_slot, name.c_str());
        return false;
    }
    const int32_t bytes = entry.bytes;
    const int16_t fileIndex = entry.fileIndex;
    const bool wasLoaded = entry.data != nullptr;
    const int32_t model = game::kScmBase + g_slot;
    if (!wasLoaded) {
        game::RequestModel(model, game::kStreamingGameRequired);
        game::LoadAllRequestedModels(false);
        ++g_requested[1];
    }
    const bool match = entry.data && entry.bytes == bytes && entry.fileIndex == fileIndex &&
                       std::memcmp(entry.data, expected.data(), static_cast<size_t>(bytes)) == 0;
    core::Log("plain files: %s script pass %u slot %d name %s bytes %d existing %u",
              match ? "PASS" : "FAILED", g_pass, g_slot, name.c_str(), bytes,
              static_cast<unsigned>(wasLoaded));
    if (!match) {
        LogMismatch(entry.data, entry.bytes, expected);
    }
    if (!wasLoaded && entry.data && entry.users == 0) {
        game::SetModelIsDeletable(model);
        game::RemoveModel(model);
    }
    if (!wasLoaded && entry.data) {
        core::Log("plain files: FAILED script release slot %d users %u", g_slot,
                  static_cast<unsigned>(entry.users));
    }
    return match && (wasLoaded || !entry.data);
}

bool TextPayload(const std::vector<uint8_t>& bytes, const char* table,
                  std::vector<uint8_t>& payload) {
    if (bytes.size() < 12 || std::memcmp(bytes.data() + 4, "TABL", 4)) {
        return false;
    }
    uint32_t length = 0;
    std::memcpy(&length, bytes.data() + 8, 4);
    if (length % 12 || length > bytes.size() - 12) {
        return false;
    }
    size_t position = 0;
    for (size_t i = 12; i < 12 + length; i += 12) {
        if (std::strncmp(reinterpret_cast<const char*>(bytes.data() + i), table, 8) == 0) {
            uint32_t offset = 0;
            std::memcpy(&offset, bytes.data() + i + 8, 4);
            position = static_cast<size_t>(offset) + (std::strcmp(table, "MAIN") == 0 ? 0u : 8u);
            break;
        }
    }
    if (!position) {
        return false;
    }
    while (position <= bytes.size() && bytes.size() - position >= 8) {
        uint32_t size = 0;
        std::memcpy(&size, bytes.data() + position + 4, 4);
        if (size > bytes.size() - position - 8) {
            return false;
        }
        if (std::memcmp(bytes.data() + position, "TDAT", 4) == 0) {
            payload.assign(bytes.begin() + position + 8, bytes.begin() + position + 8 + size);
            return !payload.empty();
        }
        position += 8 + size;
    }
    return false;
}

bool MatchTextData(size_t offset, const std::vector<uint8_t>& expected) {
    const auto& native = *reinterpret_cast<const game::PlainTextData*>(game::kPlainText + offset);
    return native.bytes == expected.size() && core::IsReadable(
        reinterpret_cast<uintptr_t>(native.data), native.bytes) &&
        std::memcmp(native.data, expected.data(), expected.size()) == 0;
}

bool CheckNativeText() {
    if (!core::EnvironmentFlag(L"RESOURCESYSTEM_NATIVE_TEXT_TEST")) {
        return true;
    }
    const registry::Content* content = registry::ActiveContent();
    const vfs::FileEntry* file = content ? content->files.Find("text/american.gxt") : nullptr;
    std::vector<uint8_t> bytes, main, mission;
    if (!file || !core::ReadWholeFile(file->physical, bytes) ||
        !TextPayload(bytes, "MAIN", main) || !TextPayload(bytes, "AMBULAE", mission) ||
        !core::VerifyPattern(game::kPlainLoadMissionText)) {
        core::Log("native text: FAILED English test source or native site");
        return false;
    }
    const bool mainMatch = MatchTextData(game::kPlainMainTextData, main);
    using LoadMission = void(__thiscall*)(void*, const char*);
    reinterpret_cast<LoadMission>(game::kPlainLoadMissionText.address)(
        reinterpret_cast<void*>(game::kPlainText), "AMBULAE");
    const bool missionMatch = MatchTextData(game::kPlainMissionTextData, mission);
    core::Log("native text: %s main TDAT %u bytes, AMBULAE mission TDAT %u bytes; native reopen",
              mainMatch && missionMatch ? "PASS" : "FAILED", static_cast<unsigned>(main.size()),
              static_cast<unsigned>(mission.size()));
    return mainMatch && missionMatch;
}

bool Start() {
    g_recordings = *reinterpret_cast<const int32_t*>(game::kPlainRecordingCount);
    g_scripts = Scripts().count;
    core::Log("plain files: registered recordings %d scripts %d", g_recordings, g_scripts);
    return g_recordings > 0 && g_recordings <= game::kPlainRecordingCapacity &&
           g_scripts > 0 && g_scripts <= game::kPlainScriptCapacity && FindRecordingSources() &&
           BeginAuditState() && CheckNativeText();
}

void __cdecl UpdatePads() {
    if (DriveSaveStart(g_pads)) {
        return;
    }
    if (!g_started) {
        game::SkipToNewGame();
    }
    g_pads();
}

void __cdecl GameProcess() {
    g_process();
    if (g_done || game::GameState() != 9 || !SaveStartReady()) {
        return;
    }
    if (!g_started) {
        g_started = GetTickCount();
        if (!Start()) {
            Finish("FAILED native registration/player state");
            return;
        }
    }
    if (!AuditPlayerValid() || GetTickCount() - g_started > 180000) {
        Finish("FAILED player state or timeout");
        return;
    }
    if (!(g_scriptPhase ? CheckScript() : CheckRecording())) {
        Finish("FAILED native loaded bytes or release");
        return;
    }
    if (++g_slot == (g_scriptPhase ? g_scripts : g_recordings)) {
        g_slot = 0;
        g_scriptPhase = !g_scriptPhase;
        if (!g_scriptPhase && ++g_pass == 2) {
            core::Log("plain files: native requests recordings %u scripts %u",
                      g_requested[0], g_requested[1]);
            Finish(g_requested[0] && g_requested[1] ? "PASSED" : "FAILED no native requests");
        }
    }
}

}  // namespace

bool CreatePlainFileTestHooks() {
    char flag[4] = {};
    if (GetEnvironmentVariableA("RESOURCESYSTEM_PLAIN_FILE_TEST", flag, 4) != 1 ||
        flag[0] != '1') {
        return false;
    }
    char seed[4] = {};
    if (GetEnvironmentVariableA("RESOURCESYSTEM_AUTOTEST_SEED_SLOT", seed, 4) != 1 ||
        seed[0] < '1' || seed[0] > '8') {
        core::Log("plain files: explicit saved starting slot 1-8 required");
        return false;
    }
    if (!core::VerifyPattern(game::kPlainSmoothRecording) ||
        !core::VerifyPattern(game::kPlainLoadScript) ||
        !core::VerifyPattern(game::kPlainRemoveRecording) || !PrepareSaveStart() ||
        !PrepareAuditState() || !game::VerifyAutotestSites()) {
        return false;
    }
    if (!core::CreateHook(game::kUpdatePads, reinterpret_cast<void*>(&UpdatePads),
                          reinterpret_cast<void**>(&g_pads), true)) {
        return false;
    }
    if (!core::CreateHook(game::kGameProcess, reinterpret_cast<void*>(&GameProcess),
                          reinterpret_cast<void**>(&g_process))) {
        core::RemoveHook(game::kUpdatePads);
        return false;
    }
    core::Log("plain files: installed; native RRR/SCM loads, no script/car playback");
    return true;
}

}  // namespace autotest
