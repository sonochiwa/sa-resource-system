#include "profile/device_counters.h"

#include "core/log.h"
#include "game/profile_addresses.h"
#include "game/render_api.h"
#include "profile/default_pool.h"
#include "profile/frame_recorder.h"

#include <windows.h>
#include <d3d9.h>

#include <intrin.h>

namespace profile {
namespace {

using DrawPrimitiveFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT,
                                                  UINT);
using ResetFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using DrawIndexedPrimitiveFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE,
                                                         INT, UINT, UINT, UINT, UINT);
using DrawPrimitiveUpFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT,
                                                    const void*, UINT);
using DrawIndexedPrimitiveUpFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE,
                                                           UINT, UINT, UINT, const void*,
                                                           D3DFORMAT, const void*, UINT);

constexpr uint32_t kMegabyte = 1024 * 1024;

bool g_attempted = false;
bool g_installed = false;
ResetFunction g_reset = nullptr;
DrawPrimitiveFunction g_drawPrimitive = nullptr;
DrawIndexedPrimitiveFunction g_drawIndexedPrimitive = nullptr;
DrawPrimitiveUpFunction g_drawPrimitiveUp = nullptr;
DrawIndexedPrimitiveUpFunction g_drawIndexedPrimitiveUp = nullptr;

HRESULT __stdcall ResetHook(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters) {
    const void* caller = _ReturnAddress();
    D3DDEVICE_CREATION_PARAMETERS creation = {};
    const HRESULT creationResult = device->GetCreationParameters(&creation);
    DWORD windowThread = 0;
    if (SUCCEEDED(creationResult)) {
        windowThread = GetWindowThreadProcessId(creation.hFocusWindow, nullptr);
    }
    core::Log("profile: reset caller %p thread %lu window thread %lu before 0x%08X",
              caller, GetCurrentThreadId(), windowThread,
              static_cast<unsigned>(device->TestCooperativeLevel()));
    if (parameters) {
        core::Log("profile: reset request %ux%u format %u count %u multisample %u/%lu "
                  "swap %u window %p windowed %d depth %d/%u flags 0x%08lX refresh %u "
                  "interval 0x%08X", parameters->BackBufferWidth, parameters->BackBufferHeight,
                  static_cast<unsigned>(parameters->BackBufferFormat), parameters->BackBufferCount,
                  static_cast<unsigned>(parameters->MultiSampleType), parameters->MultiSampleQuality,
                  static_cast<unsigned>(parameters->SwapEffect), parameters->hDeviceWindow,
                  parameters->Windowed, parameters->EnableAutoDepthStencil,
                  static_cast<unsigned>(parameters->AutoDepthStencilFormat), parameters->Flags,
                  parameters->FullScreen_RefreshRateInHz, parameters->PresentationInterval);
    }
    const unsigned before = LogDefaultPool(device, "before reset");
    const HRESULT result = g_reset(device, parameters);
    core::Log("profile: reset result 0x%08X after 0x%08X", static_cast<unsigned>(result),
              static_cast<unsigned>(device->TestCooperativeLevel()));
    LogDefaultPool(device, "after reset");
    LogDefaultPoolSurvivors(before);
    return result;
}

// The time inside a draw call is counted in TSC cycles, cheaper to read than
// QueryPerformanceCounter, and converted with the rate the recording
// measured.
void Count(uint64_t start, UINT primitives, HRESULT result) {
    g_frame.drawCycles += __rdtsc() - start;
    ++g_frame.draws;
    g_frame.primitives += primitives;
    if (FAILED(result)) {
        ++g_frame.drawErrors;
    }
}

HRESULT __stdcall DrawPrimitiveHook(IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
                                    UINT start, UINT count) {
    if (!Recording()) {
        return g_drawPrimitive(device, type, start, count);
    }
    const uint64_t cycles = __rdtsc();
    const HRESULT result = g_drawPrimitive(device, type, start, count);
    Count(cycles, count, result);
    return result;
}

HRESULT __stdcall DrawIndexedPrimitiveHook(IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
                                           INT baseVertex, UINT minIndex, UINT vertices,
                                           UINT startIndex, UINT count) {
    if (!Recording()) {
        return g_drawIndexedPrimitive(device, type, baseVertex, minIndex, vertices, startIndex,
                                      count);
    }
    const uint64_t cycles = __rdtsc();
    const HRESULT result =
        g_drawIndexedPrimitive(device, type, baseVertex, minIndex, vertices, startIndex, count);
    Count(cycles, count, result);
    return result;
}

HRESULT __stdcall DrawPrimitiveUpHook(IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
                                      UINT count, const void* data, UINT stride) {
    if (!Recording()) {
        return g_drawPrimitiveUp(device, type, count, data, stride);
    }
    const uint64_t cycles = __rdtsc();
    const HRESULT result = g_drawPrimitiveUp(device, type, count, data, stride);
    Count(cycles, count, result);
    return result;
}

HRESULT __stdcall DrawIndexedPrimitiveUpHook(IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
                                             UINT minIndex, UINT vertices, UINT count,
                                             const void* indices, D3DFORMAT format,
                                             const void* data, UINT stride) {
    if (!Recording()) {
        return g_drawIndexedPrimitiveUp(device, type, minIndex, vertices, count, indices, format,
                                        data, stride);
    }
    const uint64_t cycles = __rdtsc();
    const HRESULT result = g_drawIndexedPrimitiveUp(device, type, minIndex, vertices, count,
                                                    indices, format, data, stride);
    Count(cycles, count, result);
    return result;
}

// Replaces one vtable slot and returns what it held, nullptr on failure.
void* PatchSlot(void** vtable, size_t slot, void* hook) {
    DWORD protection = 0;
    if (!VirtualProtect(&vtable[slot], sizeof(void*), PAGE_READWRITE, &protection)) {
        core::Log("profile: vtable slot %u not writable (error %lu)",
                  static_cast<unsigned>(slot), GetLastError());
        return nullptr;
    }
    void* previous = vtable[slot];
    vtable[slot] = hook;
    VirtualProtect(&vtable[slot], sizeof(void*), protection, &protection);
    return previous;
}

}  // namespace

bool InstallResetObserver() {
    auto* device = static_cast<IDirect3DDevice9*>(game::Direct3DDevice());
    if (g_reset || !device) {
        return g_reset != nullptr;
    }
    void** vtable = *reinterpret_cast<void***>(device);
    g_reset = reinterpret_cast<ResetFunction>(
        PatchSlot(vtable, game::kDeviceReset, reinterpret_cast<void*>(&ResetHook)));
    if (g_reset) {
        core::Log("profile: reset observer installed, previous %p", g_reset);
        InstallDefaultPoolTracker(device);
    }
    return g_reset != nullptr;
}

bool InstallDeviceCounters() {
    auto* device = static_cast<IDirect3DDevice9*>(game::Direct3DDevice());
    // A second patch would make the hooks their own originals.
    if (g_attempted || !device) {
        return g_installed;
    }
    g_attempted = true;
    void** vtable = *reinterpret_cast<void***>(device);
    g_drawPrimitive = reinterpret_cast<DrawPrimitiveFunction>(
        PatchSlot(vtable, game::kDeviceDrawPrimitive, reinterpret_cast<void*>(&DrawPrimitiveHook)));
    g_drawIndexedPrimitive = reinterpret_cast<DrawIndexedPrimitiveFunction>(
        PatchSlot(vtable, game::kDeviceDrawIndexedPrimitive,
                  reinterpret_cast<void*>(&DrawIndexedPrimitiveHook)));
    g_drawPrimitiveUp = reinterpret_cast<DrawPrimitiveUpFunction>(PatchSlot(
        vtable, game::kDeviceDrawPrimitiveUp, reinterpret_cast<void*>(&DrawPrimitiveUpHook)));
    g_drawIndexedPrimitiveUp = reinterpret_cast<DrawIndexedPrimitiveUpFunction>(
        PatchSlot(vtable, game::kDeviceDrawIndexedPrimitiveUp,
                  reinterpret_cast<void*>(&DrawIndexedPrimitiveUpHook)));
    g_installed = g_drawPrimitive && g_drawIndexedPrimitive && g_drawPrimitiveUp &&
                  g_drawIndexedPrimitiveUp;
    core::Log("profile: draw counters %s on the device vtable at 0x%08X",
              g_installed ? "installed" : "NOT installed",
              static_cast<unsigned>(reinterpret_cast<uintptr_t>(vtable)));
    return g_installed;
}

uint32_t AvailableTextureMemoryMb() {
    auto* device = static_cast<IDirect3DDevice9*>(game::Direct3DDevice());
    return device ? device->GetAvailableTextureMem() / kMegabyte : 0;
}

}  // namespace profile
