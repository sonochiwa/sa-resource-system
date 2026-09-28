#pragma once

// CAnimManager::LoadAnimFiles opens anim\ped.ifp by path at start-up and
// hands the stream to LoadAnimFile, whose hook swaps any package for the
// served library of its name (anim/load_hook.h). When the content serves a
// "ped" library, the open is redirected to a stand-in stream holding only an
// empty ANP3 package named ped, so the game never opens ped.ifp and the hook
// builds the package from the library.
namespace anim {

// Redirects the call at once; LoadAnimFiles runs at game state 8.
bool RedirectPedPackage();

}  // namespace anim
