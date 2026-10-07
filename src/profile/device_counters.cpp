#include "profile/device_counters.h"

#include "core/log.h"
#include "game/profile_addresses.h"
#include "game/render_api.h"
#include "profile/frame_recorder.h"

#include <windows.h>
#include <d3d9.h>

#include <intrin.h>

namespace profile {
namespace {

using DrawPrimitiveFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT,
                                                  UINT);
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
DrawPrimitiveFunction g_drawPrimitive = nullptr;
DrawIndexedPrimitiveFunction g_drawIndexedPrimitive = nullptr;
DrawPrimitiveUpFunction g_drawPrimitiveUp = nullptr;
DrawIndexedPrimitiveUpFunction g_drawIndexedPrimitiveUp = nullptr;

// The time inside a draw call is counted in TSC cycles, cheaper to read than
// QueryPerformanceCounter, and converted with the rate the recording
// measured.
void Count(uint64_t start, UINT primitives) {
    g_frame.drawCycles += __rdtsc() - start;
    ++g_frame.draws;
    g_frame.primitives += primitives;
}

HRESULT __stdcall DrawPrimitiveHook(IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
                                    UINT start, UINT count) {
    if (!Recording()) {
        return g_drawPrimitive(device, type, start, count);
    }
    const uint64_t cycles = __rdtsc();
    const HRESULT result = g_drawPrimitive(device, type, start, count);
    Count(cycles, count);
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
    Count(cycles, count);
    return result;
}

HRESULT __stdcall DrawPrimitiveUpHook(IDirect3DDevice9* device, D3DPRIMITIVETYPE type,
                                      UINT count, const void* data, UINT stride) {
    if (!Recording()) {
        return g_drawPrimitiveUp(device, type, count, data, stride);
    }
    const uint64_t cycles = __rdtsc();
    const HRESULT result = g_drawPrimitiveUp(device, type, count, data, stride);
    Count(cycles, count);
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
    Count(cycles, count);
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
