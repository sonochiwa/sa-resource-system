#include "clothes/clothes_clump.h"

#include "game/game_api.h"
#include "game/rw_api.h"
#include "model/clump_builder.h"
#include "model/geometry_builder.h"
#include "ped/skin_stream.h"

#include <algorithm>

namespace clothes {
namespace {

// The shapes in the order of the DFF's clumps, and the names of their root
// joints there (the builder compares them case-insensitively).
constexpr Shape kFileOrder[] = {kShapeRipped, kShapeFat, kShapeNormal};
constexpr const char* kFrameNames[kShapeCount] = {"Normal", "Fat", "Ripped"};

// Push when a later node shares the parent, pop when no node hangs below.
std::vector<ped::HAnimNode> HierarchyNodes(const ClothesSkeleton& skeleton) {
    std::vector<ped::HAnimNode> nodes;
    const std::vector<ClothesJoint>& joints = skeleton.nodes;
    for (size_t node = 0; node < joints.size(); ++node) {
        uint32_t flags = 0;
        bool leaf = true;
        for (size_t other = 0; other < joints.size(); ++other) {
            flags |= other > node && joints[other].parent == joints[node].parent ? ped::kHAnimPush
                                                                                  : 0;
            leaf = leaf && joints[other].parent != static_cast<int>(node);
        }
        nodes.push_back({joints[node].boneId, flags | (leaf ? ped::kHAnimPop : 0)});
    }
    return nodes;
}

game::RpGeometry* BuildGeometry(const ClothesPlan& plan, const model::MeshData& mesh,
                                std::string& error) {
    std::vector<uint8_t> nodes(plan.skeleton.nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i) {
        nodes[i] = static_cast<uint8_t>(i);
    }
    std::vector<uint8_t> skin;
    // CClothesBuilder::CreateSkinnedClump (0x5A69D0) skins with the player's
    // matrices, so the item's flag and pad words reach nothing.
    if (!ped::SkinStream(mesh, nodes, plan.skeleton.inverseBinds, std::vector<ped::MatrixWords>(),
                         skin, error)) {
        return nullptr;
    }
    game::RpGeometry* geometry = model::CreateGeometry(mesh, plan.materials, error);
    if (!geometry) {
        return nullptr;
    }
    game::ReadSkinPlugin(geometry, skin.data(), static_cast<uint32_t>(skin.size()));
    if (!game::RpSkinGeometryGetSkin(geometry)) {
        game::RpGeometryDestroy(geometry);
        error = "the skin plugin rejected the skin data";
        return nullptr;
    }
    return geometry;
}

}  // namespace

void DescribeMaterials(const model::GltfDocument& document, ClothesPlan& plan) {
    for (const cgltf_material* material : plan.meshes[kShapeNormal].materials) {
        plan.materials.push_back(model::DescribeMaterial(document, material));
        plan.matFx = plan.matFx || model::NeedsMatFx(plan.materials.back());
    }
}

game::RpClump* BuildClothesClump(const ClothesPlan& plan, std::string& error) {
    const std::vector<ped::HAnimNode> hierarchy = HierarchyNodes(plan.skeleton);
    std::vector<model::FrameSpec> frames = {model::FrameSpec{"", -1, model::Identity()}};
    std::vector<model::AtomicSpec> atomics;
    for (const Shape shape : kFileOrder) {
        game::RpGeometry* geometry = BuildGeometry(plan, plan.meshes[shape], error);
        if (!geometry) {
            for (const model::AtomicSpec& atomic : atomics) {
                game::RpGeometryDestroy(atomic.geometry);
            }
            error = std::string(kShapeNames[shape]) + ": " + error;
            return nullptr;
        }
        const int clumpRoot = static_cast<int>(frames.size());
        frames.push_back(model::FrameSpec{"", 0, model::Identity()});
        const int first = static_cast<int>(frames.size());
        for (size_t node = 0; node < plan.skeleton.nodes.size(); ++node) {
            const ClothesJoint& joint = plan.skeleton.nodes[node];
            model::FrameSpec frame{node == 0 ? kFrameNames[shape] : joint.name,
                                   joint.parent < 0 ? clumpRoot : first + joint.parent,
                                   joint.local};
            frame.hanim = ped::HAnimStream(
                joint.boneId, node == 0 ? hierarchy : std::vector<ped::HAnimNode>(), {});
            frames.push_back(std::move(frame));
        }
        model::AtomicSpec atomic = {first, geometry, plan.matFx};
        atomic.skinned = true;
        atomics.push_back(atomic);
    }
    game::RpClump* clump = model::CreateClump(frames, atomics);
    if (!clump) {
        error = "the clump could not be created";
    }
    return clump;
}

}  // namespace clothes
