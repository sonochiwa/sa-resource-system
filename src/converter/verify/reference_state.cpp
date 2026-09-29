#include "converter/verify/reference_state.h"

#include "converter/ascii_text.h"
#include "converter/verify/dff_state.h"
#include "converter/verify/loader_frames.h"

#include <map>
#include <set>
#include <variant>

namespace verify {

namespace {

std::array<float, 3> ToArray(const formats::Vec3& vector) {
    return {vector.x, vector.y, vector.z};
}

// The engine's COL1 loader copies material, piece and the last byte as the
// lighting and leaves the fourth CColSurface byte unset.
ShapeState DescribeShape(const formats::ColSurface& surface, uint32_t version) {
    ShapeState shape;
    shape.surface = surface.material;
    shape.piece = surface.flag;
    shape.lighting = version >= 2 ? surface.brightness : surface.light;
    shape.light = version >= 2 ? surface.light : 0;
    return shape;
}

void DescribeFaces(const std::vector<formats::Vec3>& vertices,
                   const std::vector<formats::ColFace>& faces, std::vector<FaceState>& out) {
    for (const formats::ColFace& face : faces) {
        FaceState state;
        for (size_t c = 0; c < 3; ++c) {
            state.corners[c] = ToArray(vertices[face.vertices[c]]);
        }
        state.surface = face.surface.material;
        state.lighting = face.surface.light;
        out.push_back(state);
    }
}

void DescribeCollision(const convert::SourceModel& model, CollisionState& collision) {
    const formats::ColModel& col = model.collision;
    collision.present = model.hasCollision;
    if (!collision.present) {
        return;
    }
    collision.boundsMin = ToArray(col.boundsMin);
    collision.boundsMax = ToArray(col.boundsMax);
    collision.sphereCentre = ToArray(col.sphereCentre);
    collision.sphereRadius = col.sphereRadius;
    for (const formats::ColSphere& sphere : col.spheres) {
        ShapeState shape = DescribeShape(sphere.surface, col.version);
        shape.centre = ToArray(sphere.centre);
        shape.radius = sphere.radius;
        collision.spheres.push_back(shape);
    }
    for (const formats::ColBox& box : col.boxes) {
        ShapeState shape = DescribeShape(box.surface, col.version);
        shape.centre = {(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f,
                        (box.min.z + box.max.z) * 0.5f};
        shape.size = {box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z};
        collision.boxes.push_back(shape);
    }
    DescribeFaces(col.vertices, col.faces, collision.faces);
    DescribeFaces(col.shadowVertices, col.shadowFaces, collision.shadowFaces);
}

// The engine reads the 2dfx of the last atomic in stream order that has any.
void DescribeLights(const convert::SourceModel& model, std::vector<LightState>& lights) {
    for (size_t a = model.atomics.size(); a-- > 0;) {
        const convert::SourceGeometry& geometry =
            model.geometries[static_cast<size_t>(model.atomics[a].geometry)];
        if (geometry.effects.empty()) {
            continue;
        }
        for (const formats::Effect2d& effect : geometry.effects) {
            const auto* light = std::get_if<formats::LightEffect>(&effect.data);
            if (light == nullptr) {
                continue;
            }
            lights.push_back(DescribeLight(effect.position, *light));
        }
        return;
    }
}

// Explains every vanilla frame whose name or parent the frame rules change.
void Explain(const convert::SourceModel& model, const std::vector<int>& treeIndex,
             const LoaderFrames& frames, const std::string& modelName,
             std::vector<std::string>& explanations) {
    std::map<std::string, std::string> parents;
    for (const FrameState& frame : frames.frames) {
        parents[ToLowerAscii(frame.name)] = frame.parent;
    }
    for (size_t i = 0; i < model.frames.size(); ++i) {
        const std::string& vanilla = model.frames[i].name;
        const size_t node = static_cast<size_t>(treeIndex[i]);
        const std::string& loader = frames.nodeFrames[node];
        const int parent = model.frames[i].parent;
        const std::string vanillaParent =
            parent < 0 ? std::string() : model.frames[static_cast<size_t>(parent)].name;
        if (!frames.nodeNotes[node].empty()) {
            explanations.push_back("vanilla frame " + vanilla + ": " + frames.nodeNotes[node]);
        } else if (loader.empty()) {
            explanations.push_back("vanilla frame " + vanilla + " produces no frame");
        } else if (!SameName(loader, vanilla) && !(parent < 0 && SameName(loader, modelName))) {
            explanations.push_back("vanilla frame " + vanilla + " becomes " + loader +
                                   " (format.md 5.1: member frames, extra order, node<N>)");
        } else if (parent >= 0 && !SameName(parents[ToLowerAscii(loader)], vanillaParent)) {
            explanations.push_back("vanilla frame " + vanilla + ": parent " + vanillaParent +
                                   " becomes " + parents[ToLowerAscii(loader)] +
                                   " (format.md 3.3 and 5.1: parent rules)");
        }
    }
}

// The frames in the order the converter writes their nodes: depth first,
// parents first.
void PreOrder(const std::vector<std::vector<int>>& children, int frame, std::vector<int>& order) {
    order.push_back(frame);
    for (int child : children[static_cast<size_t>(frame)]) {
        PreOrder(children, child, order);
    }
}

}

void BuildReferenceState(const convert::SourceModel& model,
                         const std::vector<convert::FramePlan>& plans,
                         convert::VehicleClass vehicleClass, const std::string& modelName,
                         const convert::TextureDictionary& shared,
                         const convert::TextureDictionary& modelTextures, ModelState& state,
                         std::vector<std::string>& explanations) {
    const std::vector<int> atomics = convert::FrameAtomics(model);
    std::vector<int> order;
    for (size_t i = 0; i < model.frames.size(); ++i) {
        if (plans[i].root) {
            PreOrder(convert::NodeChildren(model, plans), static_cast<int>(i), order);
        }
    }
    std::vector<int> treeIndex(model.frames.size(), -1);
    for (size_t n = 0; n < order.size(); ++n) {
        treeIndex[static_cast<size_t>(order[n])] = static_cast<int>(n);
    }
    std::vector<TreeNode> tree;
    std::vector<GeometryState> geometries;
    for (const int i : order) {
        const convert::FramePlan& plan = plans[static_cast<size_t>(i)];
        TreeNode node;
        node.name = plan.nodeName;
        node.part = plan.part;
        node.renderPath = plan.renderPath;
        node.gtasa = true;
        node.root = plan.root;
        const int parent = model.frames[static_cast<size_t>(i)].parent;
        node.parent = parent < 0 ? -1 : treeIndex[static_cast<size_t>(parent)];
        node.local = plan.local;
        node.nodeIndex = static_cast<int>(tree.size());
        if (atomics[static_cast<size_t>(i)] >= 0) {
            const convert::SourceAtomic& atomic =
                model.atomics[static_cast<size_t>(atomics[static_cast<size_t>(i)])];
            node.geometry = static_cast<int>(geometries.size());
            geometries.push_back(DescribeGeometry(
                model.geometries[static_cast<size_t>(atomic.geometry)], atomic));
        }
        tree.push_back(node);
    }
    std::vector<std::string> problems;
    LoaderFrames frames = BuildLoaderFrames(tree, geometries, vehicleClass, modelName, problems);
    for (const std::string& problem : problems) {
        explanations.push_back("vanilla structure: " + problem);
    }
    Explain(model, treeIndex, frames, modelName, explanations);
    state.frames = std::move(frames.frames);
    state.geometries = std::move(frames.geometries);
    DescribeTextures(state.geometries, shared, modelTextures, state.textures);
    DescribeLooseTextures(state.textures, modelTextures, state.looseTextures);
    DescribeCollision(model, state.collision);
    DescribeLights(model, state.lights);
}

LightState DescribeLight(const formats::Vec3& position, const formats::LightEffect& light) {
    LightState state;
    state.position = ToArray(position);
    state.colour = {light.colour.r, light.colour.g, light.colour.b, light.colour.a};
    state.coronaTexture = light.coronaTexture;
    state.shadowTexture = light.shadowTexture;
    state.distances = {light.coronaFarClip, light.pointLightRange, light.coronaSize,
                       light.shadowSize};
    state.shadowIntensity = light.shadowColourMultiplier;
    state.shadowZDistance = light.shadowZDistance;
    state.flash = light.flashType;
    state.reflection = light.coronaReflection != 0;
    state.flare = light.flareType;
    state.flags = light.flags;
    state.hasDirection = light.hasDirection;
    state.direction = {light.direction[0], light.direction[1], light.direction[2]};
    return state;
}

}
