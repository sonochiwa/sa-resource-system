#include "vfs/stream_probe.h"

#include "core/log.h"
#include "core/module.h"
#include "core/patch.h"
#include "game/executable_check.h"
#include "game/loader_addresses.h"

#include <windows.h>

#include <cstdint>

namespace vfs {
namespace {

enum class ProbeResult {
    kOtherExecutable,
    kAlreadyRan,
    kBytesDiffer,
    kProtectFailed,
    kRedirected
};

// The probe path the game pushes; it must outlive CdStreamInit.
char g_probePath[MAX_PATH] = {};
ProbeResult g_result = ProbeResult::kOtherExecutable;
DWORD g_error = 0;

}  // namespace

void RedirectStreamProbe() {
    if (!game::IsGameExecutable()) {
        return;
    }
    // Only a loader that runs plugins after WinMain has started comes here late.
    if (*reinterpret_cast<void* const*>(game::kCdStreams) != nullptr) {
        g_result = ProbeResult::kAlreadyRan;
        return;
    }
    const DWORD length = GetModuleFileNameA(core::SelfModule(), g_probePath, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || !core::VerifySite(game::kStreamProbePath)) {
        g_result = ProbeResult::kBytesDiffer;
        return;
    }
    auto* operand = reinterpret_cast<uint32_t*>(game::kStreamProbePath.address +
                                                 game::kStreamProbePathOperand);
    DWORD protect = 0;
    if (!VirtualProtect(operand, sizeof(uint32_t), PAGE_EXECUTE_READWRITE, &protect)) {
        g_result = ProbeResult::kProtectFailed;
        g_error = GetLastError();
        return;
    }
    *operand = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g_probePath));
    VirtualProtect(operand, sizeof(uint32_t), protect, &protect);
    FlushInstructionCache(GetCurrentProcess(), operand, sizeof(uint32_t));
    g_result = ProbeResult::kRedirected;
}

void LogStreamProbe() {
    const core::CodeSite& site = game::kStreamProbePath;
    switch (g_result) {
    case ProbeResult::kOtherExecutable:
        break;
    case ProbeResult::kAlreadyRan:
        core::Log("vfs: CdStreamInit already ran; its probe used MODELS\\GTA3.IMG");
        break;
    case ProbeResult::kBytesDiffer:
        core::Log("%s @ 0x%06X: bytes differ; the probe keeps MODELS\\GTA3.IMG", site.name,
                  static_cast<unsigned>(site.address));
        break;
    case ProbeResult::kProtectFailed:
        core::Log("%s @ 0x%06X: VirtualProtect failed (error %lu)", site.name,
                  static_cast<unsigned>(site.address), g_error);
        break;
    case ProbeResult::kRedirected:
        core::Log("%s @ 0x%06X: bytes match; the probe reads %s", site.name,
                  static_cast<unsigned>(site.address), g_probePath);
        break;
    }
}

void RestoreOverlappedReads() {
    auto& overlapped = *reinterpret_cast<int32_t*>(game::kOverlappedIo);
    if (overlapped != 0) {
        return;
    }
    overlapped = 1;
    *reinterpret_cast<uint32_t*>(game::kStreamFileCreateFlags) |= FILE_FLAG_OVERLAPPED;
    core::Log("vfs: the CdStreamInit probe had failed; overlapped reads turned back on");
}

}  // namespace vfs
