#pragma once

#include "core/pattern_hook.h"

#include <cstddef>
#include <cstdint>

namespace game {

// CTrailer::SetTowLink(CVehicle*, bool), __thiscall. The native routine
// registers both references and can place the trailer at the tow bar.
inline constexpr core::PatternSite kTrailerSetTowLink = {
    "CTrailer::SetTowLink", 0x6CFDF0, "83 EC 24 56 57 8B 7C 24 30 85 FF 8B F1"};
// CVehicle::m_pTractor and m_pTrailer, maintained by the native tow link.
constexpr size_t kVehicleTractor = 0x4C4;
constexpr size_t kVehicleTrailer = 0x4C8;
// CTrailer's vftable; its layout is required before calling trailer methods.
constexpr uintptr_t kTrailerVtable = 0x871C28;

}
