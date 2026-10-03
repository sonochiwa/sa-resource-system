#pragma once

#include <cstdint>

// RenderWare 3.6 texture sampling constants the loader writes.
namespace game {

// RwTextureFilterMode and RwTextureAddressMode, packed into filterAddressing
// as filter | addressU << 8 | addressV << 12.
constexpr uint32_t kFilterNearest = 1;
constexpr uint32_t kFilterLinear = 2;
constexpr uint32_t kFilterMipNearest = 3;
constexpr uint32_t kFilterMipLinear = 4;
constexpr uint32_t kFilterLinearMipNearest = 5;
constexpr uint32_t kFilterLinearMipLinear = 6;
constexpr uint32_t kAddressWrap = 1;
constexpr uint32_t kAddressMirror = 2;
constexpr uint32_t kAddressClamp = 3;

}  // namespace game
