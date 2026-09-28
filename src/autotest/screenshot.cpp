#include "autotest/screenshot.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "game/render_api.h"

#include "miniz.h"

#include <d3d9.h>

#include <cstdint>
#include <vector>

namespace autotest {
namespace {

constexpr int kPngLevel = 6;

// Releases a COM pointer when it leaves scope.
template <typename T>
struct Held {
    T* pointer = nullptr;
    ~Held() {
        if (pointer) {
            pointer->Release();
        }
    }
};

bool Check(HRESULT result, const char* what) {
    if (FAILED(result)) {
        core::Log("render test: %s failed: 0x%08lX", what, static_cast<unsigned long>(result));
        return false;
    }
    return true;
}

// The back buffer, or a single-sampled copy of it.
bool ResolvedSurface(IDirect3DDevice9* device, IDirect3DSurface9* back,
                     const D3DSURFACE_DESC& desc, Held<IDirect3DSurface9>& resolved) {
    if (desc.MultiSampleType == D3DMULTISAMPLE_NONE) {
        back->AddRef();
        resolved.pointer = back;
        return true;
    }
    return Check(device->CreateRenderTarget(desc.Width, desc.Height, desc.Format,
                                            D3DMULTISAMPLE_NONE, 0, FALSE, &resolved.pointer,
                                            nullptr),
                 "CreateRenderTarget") &&
           Check(device->StretchRect(back, nullptr, resolved.pointer, nullptr, D3DTEXF_NONE),
                 "StretchRect");
}

// 8-bit RGB from X8R8G8B8 or A8R8G8B8, or from A2R10G10B10 (the 10-bit
// back buffer some drivers and wrappers give the game).
std::vector<uint8_t> ToRgb(const D3DLOCKED_RECT& locked, UINT width, UINT height, bool tenBit) {
    std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
    for (UINT y = 0; y < height; ++y) {
        const auto* bytes = static_cast<const uint8_t*>(locked.pBits) + y * locked.Pitch;
        const auto* row = reinterpret_cast<const uint32_t*>(bytes);
        uint8_t* out = &rgb[static_cast<size_t>(y) * width * 3];
        for (UINT x = 0; x < width; ++x) {
            const uint32_t pixel = row[x];
            const int bits = tenBit ? 10 : 8;
            const int drop = bits - 8;
            const uint32_t mask = (1u << bits) - 1;
            out[x * 3] = static_cast<uint8_t>(((pixel >> (bits * 2)) & mask) >> drop);
            out[x * 3 + 1] = static_cast<uint8_t>(((pixel >> bits) & mask) >> drop);
            out[x * 3 + 2] = static_cast<uint8_t>((pixel & mask) >> drop);
        }
    }
    return rgb;
}

}  // namespace

bool SaveBackBuffer(const std::wstring& path) {
    auto* device = static_cast<IDirect3DDevice9*>(game::Direct3DDevice());
    Held<IDirect3DSurface9> back;
    D3DSURFACE_DESC desc = {};
    if (!device || !Check(device->GetRenderTarget(0, &back.pointer), "GetRenderTarget") ||
        !Check(back.pointer->GetDesc(&desc), "GetDesc")) {
        return false;
    }
    if (desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8 &&
        desc.Format != D3DFMT_A2R10G10B10) {
        core::Log("render test: back buffer format %d is not 8- or 10-bit RGB", desc.Format);
        return false;
    }
    Held<IDirect3DSurface9> resolved;
    Held<IDirect3DSurface9> copy;
    D3DLOCKED_RECT locked = {};
    if (!ResolvedSurface(device, back.pointer, desc, resolved) ||
        !Check(device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format,
                                                   D3DPOOL_SYSTEMMEM, &copy.pointer, nullptr),
               "CreateOffscreenPlainSurface") ||
        !Check(device->GetRenderTargetData(resolved.pointer, copy.pointer),
               "GetRenderTargetData") ||
        !Check(copy.pointer->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect")) {
        return false;
    }
    const bool tenBit = desc.Format == D3DFMT_A2R10G10B10;
    const std::vector<uint8_t> rgb = ToRgb(locked, desc.Width, desc.Height, tenBit);
    copy.pointer->UnlockRect();
    size_t size = 0;
    void* png = tdefl_write_image_to_png_file_in_memory_ex(
        rgb.data(), static_cast<int>(desc.Width), static_cast<int>(desc.Height), 3, &size,
        kPngLevel, MZ_FALSE);
    if (!png) {
        core::Log("render test: PNG encoding failed");
        return false;
    }
    const auto* bytes = static_cast<const uint8_t*>(png);
    const bool written = core::WriteWholeFile(path, std::vector<uint8_t>(bytes, bytes + size));
    mz_free(png);
    core::Log("render test: %s %s (%ux%u)", written ? "wrote" : "could not write",
              core::Narrow(path).c_str(), desc.Width, desc.Height);
    return written;
}

}  // namespace autotest
