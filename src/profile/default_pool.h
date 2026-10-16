#pragma once

struct IDirect3DDevice9;

// What stops IDirect3DDevice9::Reset: Reset fails with D3DERR_INVALIDCALL
// while any D3DPOOL_DEFAULT resource or additional swap chain lives, or while
// anyone holds a reference to the back buffer or depth surface. The tracker
// records every such resource the device creates, with the module whose code
// created it, and drops it when its last reference goes.
namespace profile {

// Wraps the create methods of the device's vtable and the Release of every
// tracked resource's vtable. Once; later calls do nothing.
void InstallDefaultPoolTracker(IDirect3DDevice9* device);

// Logs the live resources by module and kind, and the references others hold
// to the back buffer and depth surface. Returns the creation counter, which
// LogDefaultPoolSurvivors takes.
unsigned LogDefaultPool(IDirect3DDevice9* device, const char* when);

// Logs the resources created before the counter that still live.
void LogDefaultPoolSurvivors(unsigned before);

}  // namespace profile
