#pragma once

#include <string>

// Debug render test: copies the back buffer to system memory with
// IDirect3DDevice9::GetRenderTargetData (through a resolve target when the
// back buffer is multisampled) and writes it as an RGB PNG.
namespace autotest {

// Call before the frame is presented. False, with the reason in the log,
// when the back buffer is not 32-bit or a Direct3D call fails.
bool SaveBackBuffer(const std::wstring& path);

}  // namespace autotest
