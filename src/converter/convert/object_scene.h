#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/material_builder.h"
#include "converter/convert/object_catalog.h"
#include "converter/convert/texture_binder.h"
#include "converter/formats/collision.h"
#include "converter/gltf/gltf_document.h"

#include <string>
#include <vector>

namespace convert {

// IDE flag bits that change what the glb holds.
constexpr uint32_t kIdeFlagDamageable = 0x1000;
constexpr uint32_t kIdeFlagTag = 0x100000;

// The atomics of an atomic model that CFileLoader::LoadAtomicFile keeps:
// SetRelatedModelInfoCB visits the clump's atomics newest first, so of the
// atomics whose frame name ends in "_dam" (damaged) and of the others, the
// first one in stream order is the one left in the model info.
struct AtomicSelection {
    int main = -1;
    int damaged = -1;
};

AtomicSelection SelectAtomics(const SourceModel& model);

// Builds the glTF scene of an objs or tobj model (format.md 9.2): the root
// node carries the model's atomic, a child with state damaged the damaged
// atomic, children with role breakable the fragment meshes, then the 2dfx
// and collision nodes. Geometry keeps the atomic's own space, because the
// engine gives the atomic a fresh frame.
bool BuildAtomicObjectScene(const SourceModel& model, const ModelDefinition& definition,
                            const formats::ColModel* collision, MaterialBuilder& materials,
                            const TextureBinder& textures, gltf::Document& document,
                            std::vector<std::string>& notes, std::string& error);

// Builds the glTF scene of an anim, hier or weap model: one node per frame
// with the vanilla name and transform (weapon frames the engine looks up
// get their role), meshes on their frames, then 2dfx and collision.
bool BuildClumpObjectScene(const SourceModel& model, const ModelDefinition& definition,
                           const formats::ColModel* collision, MaterialBuilder& materials,
                           gltf::Document& document, std::vector<std::string>& notes,
                           std::string& error);

// Adds the collision the engine binds to a model to a scene another builder
// made (a skinned clump): the bounds on the root node's extras and the
// collision nodes below it. Nothing for a model without collision.
bool AddObjectCollision(gltf::Document& document, const formats::ColModel* collision,
                        std::vector<std::string>& notes, std::string& error);

// The weapon role and side of a frame name the engine looks up, or false.
bool WeaponRole(const std::string& frameName, std::string& role, std::string& side);

}
