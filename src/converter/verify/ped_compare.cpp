#include "converter/verify/ped_compare.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace verify {

namespace {

constexpr double kInverseBindTolerance = 1e-4;
constexpr double kSameSpaceTolerance = 1e-6;
// Blender's glTF exporter skips vertex group weights at or below this.
constexpr float kPrunedWeight = 1e-4f;

// The frame of the model's only atomic, or -1; models with several atomics
// keep each on its own named frame.
int AtomicFrame(const ModelState& model) {
    int found = -1;
    for (size_t i = 0; i < model.frames.size(); ++i) {
        if (model.frames[i].geometry >= 0) {
            if (found >= 0) {
                return -1;
            }
            found = static_cast<int>(i);
        }
    }
    return found;
}

std::string FrameLabel(const std::string& name) {
    return name.empty() ? "the clump root" : "'" + name + "'";
}

void AlignAtomicFrame(const PedState& reference, PedState& converted,
                      std::vector<std::string>& explained) {
    const int from = AtomicFrame(converted.model);
    const int to = AtomicFrame(reference.model);
    if (from < 0 || to < 0) {
        return;
    }
    const std::string& target = reference.model.frames[static_cast<size_t>(to)].name;
    FrameState* match = nullptr;
    for (FrameState& frame : converted.model.frames) {
        match = SameName(frame.name, target) ? &frame : match;
    }
    FrameState& source = converted.model.frames[static_cast<size_t>(from)];
    if (match == nullptr || match == &source) {
        return;
    }
    explained.push_back("the atomic hangs on " + FrameLabel(source.name) + " instead of " +
                        FrameLabel(target) +
                        "; skinning cancels the atomic's frame, which only places the bounding "
                        "sphere");
    match->geometry = source.geometry;
    source.geometry = -1;
}

// The transform from the reference's bind space into the converted one, when
// every bone's inverse bind matrix differs by the same one.
bool BindSpaceChange(const PedState& reference, const PedState& converted,
                     convert::Matrix4& change) {
    if (reference.inverseBinds.empty() ||
        reference.inverseBinds.size() != converted.inverseBinds.size()) {
        return false;
    }
    const convert::Matrix4 inverse = convert::Multiply(
        convert::InverseAffine(reference.inverseBinds[0]), converted.inverseBinds[0]);
    change = convert::InverseAffine(inverse);
    for (size_t i = 0; i < reference.inverseBinds.size(); ++i) {
        const convert::Matrix4 predicted = convert::Multiply(reference.inverseBinds[i], inverse);
        if (convert::MaxDifference(predicted, converted.inverseBinds[i]) > kInverseBindTolerance) {
            return false;
        }
    }
    return !convert::IsIdentity(change, kSameSpaceTolerance);
}

std::array<float, 3> Apply(const convert::Matrix4& matrix, const std::array<float, 3>& point,
                           bool direction) {
    const convert::Vec3d moved = convert::TransformPoint(
        matrix, convert::Vec3d{point[0], point[1], point[2]});
    const double w[3] = {direction ? matrix.At(0, 3) : 0.0, direction ? matrix.At(1, 3) : 0.0,
                         direction ? matrix.At(2, 3) : 0.0};
    return {static_cast<float>(moved.x - w[0]), static_cast<float>(moved.y - w[1]),
            static_cast<float>(moved.z - w[2])};
}

// Moves the converted mesh and inverse bind matrices back into the
// reference's bind space.
void AlignBindSpace(const PedState& reference, PedState& converted,
                    std::vector<std::string>& explained) {
    convert::Matrix4 change;
    if (!BindSpaceChange(reference, converted, change)) {
        return;
    }
    const convert::Matrix4 back = convert::InverseAffine(change);
    for (GeometryState& geometry : converted.model.geometries) {
        for (VertexState& vertex : geometry.vertices) {
            vertex.position = Apply(back, vertex.position, false);
            vertex.normal = Apply(back, vertex.normal, true);
        }
    }
    for (convert::Matrix4& inverseBind : converted.inverseBinds) {
        inverseBind = convert::Multiply(inverseBind, change);
    }
    explained.push_back("the mesh is bound in another space (vertices and inverse bind "
                        "matrices differ by one transform); it skins to the same place and the "
                        "engine reads bone positions from the matrices only relative to each "
                        "other");
}

// A point filter without mip levels (RW 1) comes back from Blender as the
// point mip filter (3): its exporter writes NEAREST_MIPMAP_NEAREST for
// Closest. On a raster with one level both sample level 0 by point.
void AlignSingleLevelFilters(const std::vector<TextureState>& reference,
                             std::vector<TextureState>& converted,
                             std::vector<std::string>& explained) {
    constexpr uint32_t kFilterMask = 0xFF;
    constexpr uint32_t kNearest = 1;
    constexpr uint32_t kMipNearest = 3;
    for (TextureState& texture : converted) {
        for (const TextureState& original : reference) {
            if (!SameName(texture.name, original.name) || texture.levels > 1 ||
                (original.filterAddressing & kFilterMask) != kNearest ||
                (texture.filterAddressing & kFilterMask) != kMipNearest ||
                (texture.filterAddressing & ~kFilterMask) !=
                    (original.filterAddressing & ~kFilterMask)) {
                continue;
            }
            explained.push_back("texture " + texture.name +
                                ": point filter with mip selection on a one-level raster, "
                                "which samples as the TXD's point filter (Blender writes "
                                "NEAREST_MIPMAP_NEAREST for Closest)");
            texture.filterAddressing = original.filterAddressing;
        }
    }
}

// Drops influences of kPrunedWeight or less, as Blender's exporter does, and
// divides the rest by their sum, as CClumpModelInfo::SetClump does.
void PruneAndNormaliseWeights(PedState& state) {
    for (GeometryState& geometry : state.model.geometries) {
        for (VertexState& vertex : geometry.vertices) {
            std::array<float, 4> weights = vertex.weights;
            float sum = 0.0f;
            for (float& weight : weights) {
                weight = weight <= kPrunedWeight ? 0.0f : weight;
                sum += weight;
            }
            for (float& weight : weights) {
                weight = sum > 0.0f ? weight / sum : weight;
            }
            SetSkin(vertex, vertex.bones, weights);
        }
    }
}

// Removes triangles with two corners at one position: they cover no pixel,
// and Blender drops them.
size_t RemoveDegenerateTriangles(PedState& state) {
    size_t removed = 0;
    for (GeometryState& geometry : state.model.geometries) {
        std::vector<std::array<uint32_t, 3>> triangles;
        std::vector<int> materials;
        for (size_t t = 0; t < geometry.triangles.size(); ++t) {
            const std::array<uint32_t, 3>& corners = geometry.triangles[t];
            const auto& a = geometry.vertices[corners[0]].position;
            const auto& b = geometry.vertices[corners[1]].position;
            const auto& c = geometry.vertices[corners[2]].position;
            if (a == b || b == c || a == c) {
                ++removed;
                continue;
            }
            triangles.push_back(corners);
            materials.push_back(geometry.triangleMaterials[t]);
        }
        geometry.triangles = std::move(triangles);
        geometry.triangleMaterials = std::move(materials);
    }
    return removed;
}

void CompareSkins(const PedState& reference, const PedState& converted, CompareReport& report) {
    if (reference.boneIds != converted.boneIds ||
        reference.inverseBinds.size() != converted.inverseBinds.size()) {
        report.differences.push_back("skin: the bone lists differ");
        return;
    }
    double worst = 0.0;
    for (size_t i = 0; i < reference.inverseBinds.size(); ++i) {
        const double drift =
            convert::MaxDifference(reference.inverseBinds[i], converted.inverseBinds[i]);
        worst = std::max(worst, drift);
        if (drift > kInverseBindTolerance) {
            report.differences.push_back("skin: inverse bind matrix of bone " +
                                         std::to_string(reference.boneIds[i]) + " differs by " +
                                         std::to_string(drift));
        }
    }
    if (reference.inverseBindWords != converted.inverseBindWords) {
        report.differences.push_back("skin: the flag and pad words of the inverse bind matrices "
                                     "differ");
    }
    report.summary.push_back("skin: " + std::to_string(reference.boneIds.size()) +
                             " bones in stock order, inverse bind matrices within " +
                             std::to_string(worst) + ", their flag and pad words exact");
}

std::string NodeText(const ped::HAnimNode& node) {
    return "bone " + std::to_string(node.boneId) + " flags " + std::to_string(node.flags);
}

// The node order and the push and pop flags decide which bone the engine
// animates below which, and the skin's bone indices count in that order.
void CompareHierarchies(const PedState& reference, const PedState& converted,
                        CompareReport& report) {
    const size_t differences = report.differences.size();
    if (reference.header.flags != converted.header.flags ||
        reference.header.keyFrameSize != converted.header.keyFrameSize) {
        report.differences.push_back(
            "hierarchy flags " + std::to_string(reference.header.flags) + " and key frame size " +
            std::to_string(reference.header.keyFrameSize) + " become " +
            std::to_string(converted.header.flags) + " and " +
            std::to_string(converted.header.keyFrameSize));
    }
    const size_t count = std::max(reference.hierarchy.size(), converted.hierarchy.size());
    for (size_t i = 0; i < count; ++i) {
        const bool inLeft = i < reference.hierarchy.size();
        const bool inRight = i < converted.hierarchy.size();
        if (inLeft && inRight && reference.hierarchy[i].boneId == converted.hierarchy[i].boneId &&
            reference.hierarchy[i].flags == converted.hierarchy[i].flags) {
            continue;
        }
        report.differences.push_back(
            "hierarchy node " + std::to_string(i) + ": " +
            (inLeft ? NodeText(reference.hierarchy[i]) : std::string("none")) + " -> " +
            (inRight ? NodeText(converted.hierarchy[i]) : std::string("none")));
    }
    if (report.differences.size() == differences) {
        report.summary.push_back("hierarchy: " + std::to_string(count) +
                                 " nodes, order and push/pop flags, header");
    }
}

CompareReport CompareAligned(const PedState& reference, const PedState& converted) {
    CompareReport report;
    CompareStates(reference.model, converted.model, report);
    CompareHierarchies(reference, converted, report);
    CompareSkins(reference, converted, report);
    return report;
}

}

CompareReport ComparePeds(const PedState& reference, const PedState& converted) {
    std::vector<std::string> explained;
    PedState left = reference;
    PedState right = converted;
    AlignAtomicFrame(left, right, explained);
    AlignBindSpace(left, right, explained);
    AlignSingleLevelFilters(left.model.textures, right.model.textures, explained);
    AlignSingleLevelFilters(left.model.unusedTextures, right.model.unusedTextures, explained);
    const size_t leftDegenerate = RemoveDegenerateTriangles(left);
    const size_t rightDegenerate = RemoveDegenerateTriangles(right);
    if (leftDegenerate != rightDegenerate) {
        explained.push_back("degenerate triangles (two corners at one position, no pixels): " +
                            std::to_string(leftDegenerate) + " in the DFF, " +
                            std::to_string(rightDegenerate) + " in the glb");
    }
    CompareReport report = CompareAligned(left, right);
    if (!report.differences.empty()) {
        PruneAndNormaliseWeights(left);
        PruneAndNormaliseWeights(right);
        CompareReport pruned = CompareAligned(left, right);
        if (pruned.differences.size() < report.differences.size()) {
            explained.push_back(
                "skin weights compared without influences of 1e-4 or less and divided by their "
                "sum (Blender's exporter drops such influences, CClumpModelInfo::SetClump "
                "normalises at load; a dropped influence moves a vertex by at most 0.1 mm per "
                "metre of bone travel); " +
                std::to_string(report.differences.size()) + " differences as stored");
            report = std::move(pruned);
        }
    }
    report.explained.insert(report.explained.begin(), explained.begin(), explained.end());
    return report;
}

}
