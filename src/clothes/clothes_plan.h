#pragma once

#include "model/gltf_document.h"
#include "model/material_builder.h"
#include "model/mesh_data.h"
#include "model/rigid_frames.h"
#include "model/transform.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// A clothing glb (format.md 6.2) laid out as the three clumps of a player.img
// DFF: one skeleton, and per body shape a skinned mesh in vanilla vertex
// order, which the clothes builder blends vertex by vertex.
namespace clothes {

enum Shape : size_t { kShapeNormal, kShapeFat, kShapeRipped, kShapeCount };

// extras.gtasa.bodyShape values.
constexpr const char* kShapeNames[kShapeCount] = {"normal", "fat", "ripped"};

struct ClothesJoint {
    std::string name;
    int32_t boneId = -1;
    // Node index of the parent, -1 for the root.
    int parent = -1;
    // Transform relative to the parent, GTA axes, without scale and shear:
    // joints drop them (format.md 5.2).
    model::Mat4 local;
};

// The joints of normal's skin in hierarchy order: the depth-first order of
// their tree, siblings in skin order, which for converter output is the
// vanilla node order.
struct ClothesSkeleton {
    std::vector<ClothesJoint> nodes;
    std::vector<const cgltf_node*> jointNodes;
    // By node, GTA axes.
    std::vector<model::Mat4> inverseBinds;
    // The root joint's rest transform times its inverse bind matrix: the
    // transform that moves the meshes into the joints' rest space, where the
    // builder needs them. Identity for converter output.
    model::Mat4 bindChange;
    bool rebind = false;
    // Joints whose scale or shear the skeleton drops.
    std::vector<model::RigidNode> rigid;
};

struct ClothesPlan {
    ClothesSkeleton skeleton;
    // Vanilla vertex order; JOINTS_0 values are node indices; every shape
    // holds normal's triangles.
    std::array<model::MeshData, kShapeCount> meshes;
    // The materials of normal's primitives; DescribeMaterials fills them.
    std::vector<model::MaterialSpec> materials;
    bool matFx = false;
};

// The clothes builder keeps the node IDs of an item in an array of 64.
constexpr size_t kMaxNodes = 64;

bool PlanSkeleton(const model::GltfDocument& document, const cgltf_skin& skin,
                  ClothesSkeleton& skeleton, std::string& error);

// Reads a body-shape mesh through its _VERTEX_ID attribute into vanilla
// order (the first vertex of every ID is kept) and maps its joints to nodes.
bool ReadShapeMesh(const model::GltfDocument& document, const cgltf_node& node,
                   const ClothesSkeleton& skeleton, model::MeshData& mesh, std::string& error);

// Checks the item (format.md 6.2 loader checks) and plans its skeleton and
// meshes. warnings collects what the loader repaired.
bool PlanClothes(const model::GltfDocument& document, ClothesPlan& plan,
                 std::vector<std::string>& warnings, std::string& error);

}  // namespace clothes
