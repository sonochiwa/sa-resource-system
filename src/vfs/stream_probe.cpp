#include "vfs/stream_probe.h"

#include "core/log.h"
#include "core/module.h"
#include "core/patch.h"
#include "game/loader_addresses.h"

#include <windows.h>

#include <cstdint>

namespace vfs {
namespace {

// The probe path the game pushes; it must outlive CdStreamInit.
char g_probePath[MAX_PATH] = {};

}  // namespace

void RedirectStreamProbe() {
    const bool late = *reinterpret_cast<void* const*>(game::kCdStreams) != nullptr;
    if (late) {
        core::Log("vfs: CdStreamInit already ran; its probe used MODELS\\GTA3.IMG");
        return;
    }
    const DWORD length = GetModuleFileNameA(core::SelfModule(), g_probePath, MAX_PATH);
    if (length == 0 || length >= MAX_PATH || !core::VerifySite(game::kStreamProbePath)) {
        core::Log("vfs: the CdStreamInit probe keeps MODELS\\GTA3.IMG");
        return;
    }
    auto* operand = reinterpret_cast<uint32_t*>(game::kStreamProbePath.address +
                                                 game::kStreamProbePathOperand);
    DWORD protect = 0;
    if (!VirtualProtect(operand, sizeof(uint32_t), PAGE_EXECUTE_READWRITE, &protect)) {
        core::Log("vfs: CdStreamInit probe: VirtualProtect failed (error %lu)", GetLastError());
        return;
    }
    // One store, so the game thread reads either the old or the new address.
    *reinterpret_cast<volatile uint32_t*>(operand) =
        static_cast<uint32_t>(reinterpret_cast<uintptr_t>(g_probePath));
    VirtualProtect(operand, sizeof(uint32_t), protect, &protect);
    FlushInstructionCache(GetCurrentProcess(), operand, sizeof(uint32_t));
    const bool raced = *reinterpret_cast<void* const*>(game::kCdStreams) != nullptr;
    core::Log("vfs: the CdStreamInit probe reads %s%s", g_probePath,
              raced ? " unless it had already started" : "");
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
