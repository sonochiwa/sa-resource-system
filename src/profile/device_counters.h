#pragma once

#include <cstdint>

// Draw calls of the Direct3D 9 device RenderWare renders with: the four draw
// methods of its vtable are replaced by counters that chain to whatever the
// vtable held, a driver's function or another plugin's wrapper.
namespace profile {

// Patches the vtable once the device exists; later calls do nothing. False
// when there is no device yet or a slot cannot be written.
bool InstallDeviceCounters();

// Observes Reset before saved-game startup, preserving its arguments and
// result, and logs what would make it fail (default_pool.h). Does not reset
// the device or retain any Direct3D resources.
bool InstallResetObserver();

// IDirect3DDevice9::GetAvailableTextureMem in megabytes, 0 without a device.
uint32_t AvailableTextureMemoryMb();

}  // namespace profile
