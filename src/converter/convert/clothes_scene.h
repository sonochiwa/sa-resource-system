#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/material_builder.h"
#include "converter/gltf/gltf_document.h"
#include "converter/librw_session.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// A clothes item: the three clumps of its player.img DFF, one per body shape,
// and their glTF form (format.md 6.2).
namespace convert {

// Order of the shapes in a ClothesModel and of the mesh nodes in the glb.
enum BodyShape : size_t { kShapeNormal, kShapeFat, kShapeRipped, kShapeCount };

// extras.gtasa.bodyShape values, and the atomic frame names the clothes
// builder looks the atomics up by (case-insensitively).
constexpr const char* kBodyShapeNames[kShapeCount] = {"normal", "fat", "ripped"};

struct ClothesModel {
    std::array<SourceModel, kShapeCount> shapes;
};

// The joints of a clothes clump: the frame carrying the HAnim hierarchy (the
// atomic's frame, bone 0) and the frame of every hierarchy node in node
// order, which is the skin's bone order.
struct ClothesSkeleton {
    int hierarchyFrame = -1;
    std::vector<int> nodeFrames;
};

// Splits a clothes DFF into its clumps and orders them by the name of their
// atomic's frame.
bool LoadClothesModel(LibrwSession& session, const std::vector<uint8_t>& dff,
                      ClothesModel& model, std::string& error);

bool ReadClothesSkeleton(const SourceModel& model, ClothesSkeleton& skeleton, std::string& error);

// Push when a later node shares the parent, pop when no node hangs below;
// parents are node indices, -1 for the root.
uint32_t DerivedNodeFlags(const std::vector<int>& parents, size_t node);

// Node index of each node's parent, -1 for the root.
std::vector<int> NodeParents(const SourceModel& model, const ClothesSkeleton& skeleton);

// Adds the item to the document: a root, the joints of the normal clump, one
// skin and three skinned mesh nodes marked bodyShape. All three meshes hold
// the vanilla vertices in vanilla order with a _VERTEX_ID attribute, and
// share the index buffers of normal's triangles.
bool BuildClothesScene(const ClothesModel& model, const std::string& item,
                       MaterialBuilder& materials, gltf::Document& document,
                       std::vector<std::string>& notes, std::string& error);

}
