#include "profile/default_pool.h"

#include "core/log.h"
#include "core/module.h"

#include <windows.h>
#include <d3d9.h>

#include <intrin.h>

#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

namespace profile {
namespace {

// IDirect3DDevice9 and IUnknown vtable slots.
constexpr size_t kRelease = 2;
constexpr size_t kCreateAdditionalSwapChain = 13;
constexpr size_t kCreateTexture = 23;
constexpr size_t kCreateVolumeTexture = 24;
constexpr size_t kCreateCubeTexture = 25;
constexpr size_t kCreateVertexBuffer = 26;
constexpr size_t kCreateIndexBuffer = 27;
constexpr size_t kCreateRenderTarget = 28;
constexpr size_t kCreateDepthStencilSurface = 29;
constexpr size_t kCreateOffscreenPlainSurface = 36;

using ReleaseFunction = ULONG(__stdcall*)(IUnknown*);
using SwapChainFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*,
                                              IDirect3DSwapChain9**);
using TextureFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, UINT, UINT, UINT, DWORD,
                                            D3DFORMAT, D3DPOOL, IDirect3DTexture9**, HANDLE*);
using VolumeFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, UINT, UINT, UINT, UINT, DWORD,
                                           D3DFORMAT, D3DPOOL, IDirect3DVolumeTexture9**,
                                           HANDLE*);
using CubeFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, UINT, UINT, DWORD, D3DFORMAT,
                                         D3DPOOL, IDirect3DCubeTexture9**, HANDLE*);
using VertexBufferFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, UINT, DWORD, DWORD, D3DPOOL,
                                                 IDirect3DVertexBuffer9**, HANDLE*);
using IndexBufferFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, UINT, DWORD, D3DFORMAT,
                                                D3DPOOL, IDirect3DIndexBuffer9**, HANDLE*);
using TargetFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, UINT, UINT, D3DFORMAT,
                                           D3DMULTISAMPLE_TYPE, DWORD, BOOL,
                                           IDirect3DSurface9**, HANDLE*);
using PlainFunction = HRESULT(__stdcall*)(IDirect3DDevice9*, UINT, UINT, D3DFORMAT, D3DPOOL,
                                          IDirect3DSurface9**, HANDLE*);

struct Resource {
    unsigned serial;
    const char* kind;
    const std::string* module;
    UINT size;
};

std::mutex g_mutex;
bool g_installed = false;
unsigned g_serial = 0;
std::unordered_map<void*, Resource> g_live;
std::unordered_map<void**, ReleaseFunction> g_releases;
std::unordered_map<HMODULE, std::string> g_modules;
SwapChainFunction g_swapChain = nullptr;
TextureFunction g_texture = nullptr;
VolumeFunction g_volume = nullptr;
CubeFunction g_cube = nullptr;
VertexBufferFunction g_vertexBuffer = nullptr;
IndexBufferFunction g_indexBuffer = nullptr;
TargetFunction g_renderTarget = nullptr;
TargetFunction g_depthStencil = nullptr;
PlainFunction g_plain = nullptr;

void* Patch(void** vtable, size_t slot, void* hook) {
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

// The file name of the module holding an address; caller holds g_mutex.
const std::string* ModuleOf(const void* address) {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       static_cast<LPCWSTR>(address), &module);
    auto [entry, added] = g_modules.try_emplace(module);
    if (added) {
        wchar_t path[MAX_PATH] = {};
        const DWORD length = module ? GetModuleFileNameW(module, path, MAX_PATH) : 0;
        const std::wstring name(path, length);
        const size_t slash = name.find_last_of(L"\\/");
        entry->second = length ? core::Narrow(name.substr(slash + 1)) : "(no module)";
    }
    return &entry->second;
}

ULONG __stdcall ReleaseHook(IUnknown* self) {
    ReleaseFunction original = nullptr;
    {
        std::lock_guard lock(g_mutex);
        original = g_releases.at(*reinterpret_cast<void***>(self));
    }
    const ULONG count = original(self);
    if (count == 0) {
        std::lock_guard lock(g_mutex);
        g_live.erase(self);
    }
    return count;
}

void Track(HRESULT result, void* object, const char* kind, const void* caller, UINT size) {
    if (FAILED(result) || !object) {
        return;
    }
    std::lock_guard lock(g_mutex);
    void** vtable = *static_cast<void***>(object);
    if (g_releases.count(vtable) == 0) {
        void* previous = Patch(vtable, kRelease, reinterpret_cast<void*>(&ReleaseHook));
        if (!previous) {
            return;
        }
        g_releases.emplace(vtable, reinterpret_cast<ReleaseFunction>(previous));
    }
    g_live[object] = {++g_serial, kind, ModuleOf(caller), size};
}

HRESULT __stdcall SwapChainHook(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters,
                                IDirect3DSwapChain9** chain) {
    const HRESULT result = g_swapChain(device, parameters, chain);
    Track(result, chain ? *chain : nullptr, "swap chain", _ReturnAddress(), 0);
    return result;
}

HRESULT __stdcall TextureHook(IDirect3DDevice9* device, UINT width, UINT height, UINT levels,
                              DWORD usage, D3DFORMAT format, D3DPOOL pool,
                              IDirect3DTexture9** texture, HANDLE* shared) {
    const HRESULT result =
        g_texture(device, width, height, levels, usage, format, pool, texture, shared);
    if (pool == D3DPOOL_DEFAULT) {
        Track(result, texture ? *texture : nullptr,
              usage & D3DUSAGE_RENDERTARGET ? "render target texture" : "texture",
              _ReturnAddress(), width * height);
    }
    return result;
}

HRESULT __stdcall VolumeHook(IDirect3DDevice9* device, UINT width, UINT height, UINT depth,
                             UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool,
                             IDirect3DVolumeTexture9** texture, HANDLE* shared) {
    const HRESULT result =
        g_volume(device, width, height, depth, levels, usage, format, pool, texture, shared);
    if (pool == D3DPOOL_DEFAULT) {
        Track(result, texture ? *texture : nullptr, "volume texture", _ReturnAddress(),
              width * height * depth);
    }
    return result;
}

HRESULT __stdcall CubeHook(IDirect3DDevice9* device, UINT edge, UINT levels, DWORD usage,
                           D3DFORMAT format, D3DPOOL pool, IDirect3DCubeTexture9** texture,
                           HANDLE* shared) {
    const HRESULT result = g_cube(device, edge, levels, usage, format, pool, texture, shared);
    if (pool == D3DPOOL_DEFAULT) {
        Track(result, texture ? *texture : nullptr, "cube texture", _ReturnAddress(),
              edge * edge);
    }
    return result;
}

HRESULT __stdcall VertexBufferHook(IDirect3DDevice9* device, UINT length, DWORD usage,
                                   DWORD fvf, D3DPOOL pool, IDirect3DVertexBuffer9** buffer,
                                   HANDLE* shared) {
    const HRESULT result = g_vertexBuffer(device, length, usage, fvf, pool, buffer, shared);
    if (pool == D3DPOOL_DEFAULT) {
        Track(result, buffer ? *buffer : nullptr, "vertex buffer", _ReturnAddress(), length);
    }
    return result;
}

HRESULT __stdcall IndexBufferHook(IDirect3DDevice9* device, UINT length, DWORD usage,
                                  D3DFORMAT format, D3DPOOL pool,
                                  IDirect3DIndexBuffer9** buffer, HANDLE* shared) {
    const HRESULT result = g_indexBuffer(device, length, usage, format, pool, buffer, shared);
    if (pool == D3DPOOL_DEFAULT) {
        Track(result, buffer ? *buffer : nullptr, "index buffer", _ReturnAddress(), length);
    }
    return result;
}

HRESULT __stdcall RenderTargetHook(IDirect3DDevice9* device, UINT width, UINT height,
                                   D3DFORMAT format, D3DMULTISAMPLE_TYPE samples,
                                   DWORD quality, BOOL lockable, IDirect3DSurface9** surface,
                                   HANDLE* shared) {
    const HRESULT result = g_renderTarget(device, width, height, format, samples, quality,
                                          lockable, surface, shared);
    Track(result, surface ? *surface : nullptr, "render target", _ReturnAddress(),
          width * height);
    return result;
}

HRESULT __stdcall DepthStencilHook(IDirect3DDevice9* device, UINT width, UINT height,
                                   D3DFORMAT format, D3DMULTISAMPLE_TYPE samples,
                                   DWORD quality, BOOL discard, IDirect3DSurface9** surface,
                                   HANDLE* shared) {
    const HRESULT result = g_depthStencil(device, width, height, format, samples, quality,
                                          discard, surface, shared);
    Track(result, surface ? *surface : nullptr, "depth surface", _ReturnAddress(),
          width * height);
    return result;
}

HRESULT __stdcall PlainHook(IDirect3DDevice9* device, UINT width, UINT height,
                            D3DFORMAT format, D3DPOOL pool, IDirect3DSurface9** surface,
                            HANDLE* shared) {
    const HRESULT result = g_plain(device, width, height, format, pool, surface, shared);
    if (pool == D3DPOOL_DEFAULT) {
        Track(result, surface ? *surface : nullptr, "plain surface", _ReturnAddress(),
              width * height);
    }
    return result;
}

template <typename Function>
void Wrap(void** vtable, size_t slot, Function hook, Function& original) {
    original = reinterpret_cast<Function>(Patch(vtable, slot, reinterpret_cast<void*>(hook)));
}

// The references others hold to a surface the device returns with one more.
template <typename Get>
ULONG OtherReferences(Get get) {
    IDirect3DSurface9* surface = nullptr;
    return SUCCEEDED(get(&surface)) && surface ? surface->Release() : 0;
}

}  // namespace

void InstallDefaultPoolTracker(IDirect3DDevice9* device) {
    if (g_installed || !device) {
        return;
    }
    g_installed = true;
    void** vtable = *reinterpret_cast<void***>(device);
    Wrap(vtable, kCreateAdditionalSwapChain, &SwapChainHook, g_swapChain);
    Wrap(vtable, kCreateTexture, &TextureHook, g_texture);
    Wrap(vtable, kCreateVolumeTexture, &VolumeHook, g_volume);
    Wrap(vtable, kCreateCubeTexture, &CubeHook, g_cube);
    Wrap(vtable, kCreateVertexBuffer, &VertexBufferHook, g_vertexBuffer);
    Wrap(vtable, kCreateIndexBuffer, &IndexBufferHook, g_indexBuffer);
    Wrap(vtable, kCreateRenderTarget, &RenderTargetHook, g_renderTarget);
    Wrap(vtable, kCreateDepthStencilSurface, &DepthStencilHook, g_depthStencil);
    Wrap(vtable, kCreateOffscreenPlainSurface, &PlainHook, g_plain);
    const bool all = g_swapChain && g_texture && g_volume && g_cube && g_vertexBuffer &&
                     g_indexBuffer && g_renderTarget && g_depthStencil && g_plain;
    core::Log("profile: default pool tracker %s", all ? "installed" : "NOT fully installed");
}

unsigned LogDefaultPool(IDirect3DDevice9* device, const char* when) {
    const ULONG back = OtherReferences([device](IDirect3DSurface9** surface) {
        return device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, surface);
    });
    const ULONG depth = OtherReferences([device](IDirect3DSurface9** surface) {
        return device->GetDepthStencilSurface(surface);
    });
    std::lock_guard lock(g_mutex);
    core::Log("profile: %s: %u default pool resources live, back buffer held %lu, depth held %lu",
              when, static_cast<unsigned>(g_live.size()), back, depth);
    std::map<std::pair<std::string, std::string>, std::pair<unsigned, unsigned long long>> groups;
    for (const auto& [object, resource] : g_live) {
        auto& group = groups[{*resource.module, resource.kind}];
        ++group.first;
        group.second += resource.size;
    }
    for (const auto& [key, group] : groups) {
        core::Log("profile:   %s: %u %s, %llu units", key.first.c_str(), group.first,
                  key.second.c_str(), group.second);
    }
    return g_serial;
}

void LogDefaultPoolSurvivors(unsigned before) {
    std::lock_guard lock(g_mutex);
    for (const auto& [object, resource] : g_live) {
        if (resource.serial <= before) {
            core::Log("profile:   survived reset: %s %p #%u from %s, %u units", resource.kind,
                      object, resource.serial, resource.module->c_str(), resource.size);
        }
    }
}

}  // namespace profile
