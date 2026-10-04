#pragma once

#include "collision/col_entry.h"
#include "model/gltf_document.h"

#include <cstdint>
#include <string>

// The collision of a glb (format.md 11), compiled the same way for every
// model that takes it from its glb: world objects into their COL archive
// entries, vehicles into the Collision Model chunk of their clump.
namespace collision {

// What differs between those models.
struct Rules {
    // The lighting of faces, spheres and boxes that set none: day in the low
    // nibble, night in the high one.
    uint8_t lighting = 0;
    // A model without spheres, boxes or faces is rejected.
    bool required = false;
};

// Defaults measured on the vanilla files, the values the game's own tools
// wrote: world objects day 15 (406899 of 1191528 COL archive faces, the most
// common day value) and night 0 (264298, the most common night value);
// vehicles day and night 15 (all 2682 faces of the DFF collision chunks).
// Vehicles need collision: CFileLoader::LoadVehicleObject (0x5B6F30) gives
// the model info none, only the clump's chunk does (CCollisionPlugin,
// 0x41B1D0), and CVehicle::GetHeightAboveRoad (0x6D63F0) reads it unchecked.
constexpr Rules kWorldObjectRules = {0x0F, false};
constexpr Rules kVehicleRules = {0xFF, true};

// Spheres and boxes from their nodes, faces and shadow faces from collision
// meshes, in node order (depth first below the root), all relative to the
// root in GTA axes; face groups after the faces; the root's collisionBounds,
// or the bounds around every shape and vertex. False with a reason when the
// glb's collision cannot be expressed as COL data.
bool BuildModel(const model::GltfDocument& document, const Rules& rules, Model& model,
                std::string& error);

}  // namespace collision
