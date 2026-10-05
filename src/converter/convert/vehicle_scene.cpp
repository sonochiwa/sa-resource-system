#include "converter/convert/vehicle_scene.h"

#include "converter/convert/clump_atomics.h"
#include "converter/convert/collision_builder.h"
#include "converter/convert/frame_plan.h"
#include "converter/convert/mesh_builder.h"
#include "converter/convert/object_effects.h"
#include "converter/convert/transform.h"
#include "converter/json_writer.h"

namespace convert {

namespace {

constexpr int kFormatVersion = 1;

void WritePart(JsonWriter& json, const model::NodeExtras& part) {
    if (!part.role.empty()) {
        json.StringField("role", part.role);
    }
    if (!part.side.empty()) {
        json.StringField("side", part.side);
    }
    if (part.index != 0) {
        json.IntField("index", part.index);
    }
    if (!part.motion.empty()) {
        json.StringField("motion", part.motion);
    }
    if (!part.dummy.empty()) {
        json.StringField("dummy", part.dummy);
    }
    if (!part.upgradeSlot.empty()) {
        json.StringField("upgradeSlot", part.upgradeSlot);
    }
    if (!part.state.empty()) {
        json.StringField("state", part.state);
    }
    if (!part.lod.empty()) {
        json.StringField("lod", part.lod);
    }
}

// The GTA data of a frame node; a frame without any has no extras, since
// every node is a frame (format.md 5.3).
std::string NodeExtras(const FramePlan& plan, const SourceModel& model) {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    WritePart(json, plan.part);
    if (!plan.renderPath.empty()) {
        json.StringField("renderPath", plan.renderPath);
    }
    if (plan.root) {
        json.IntField("formatVersion", kFormatVersion);
        if (model.hasCollision) {
            WriteCollisionBounds(json, model.collision);
        }
    }
    json.EndObject();
    json.EndObject();
    return json.Text() == R"({"gtasa":{}})" ? std::string() : json.Text();
}

// CClumpModelInfo::SetClump counts the 2dfx of the first atomic with any in
// the clump's atomic list. RpClumpAddAtomic prepends, so that is the last
// such atomic in stream order; the effects of the others are never read.
int EffectAtomic(const SourceModel& model) {
    for (size_t i = model.atomics.size(); i-- > 0;) {
        const SourceAtomic& atomic = model.atomics[i];
        if (!model.geometries[static_cast<size_t>(atomic.geometry)].effects.empty()) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

class SceneBuilder {
public:
    SceneBuilder(const SourceModel& source, MaterialBuilder& builder, gltf::Document& target,
                 std::vector<std::string>& messages)
        : model(source), materials(builder), document(target), notes(messages),
          atomics(FrameAtomics(source)),
          effectAtomic(EffectAtomic(source)) {}

    bool Build(const std::vector<FramePlan>& framePlans, std::string& error) {
        plans = &framePlans;
        children = NodeChildren(model, framePlans);
        nodes.assign(model.frames.size(), -1);
        for (size_t i = 0; i < model.frames.size(); ++i) {
            if (framePlans[i].root) {
                root = AddFrame(static_cast<int>(i));
            }
        }
        return AttachMeshes(error);
    }

    int Root() const { return root; }

private:
    int AddFrame(int frame) {
        const FramePlan& plan = (*plans)[static_cast<size_t>(frame)];
        gltf::Node node;
        node.name = plan.nodeName;
        node.extras = NodeExtras(plan, model);
        if (!plan.root) {
            SetNodeTransform(GtaToGltf(plan.local), node);
        }
        const int index = document.AddNode(std::move(node));
        nodes[static_cast<size_t>(frame)] = index;
        for (int child : children[static_cast<size_t>(frame)]) {
            const int childNode = AddFrame(child);
            document.nodes[static_cast<size_t>(index)].children.push_back(childNode);
        }
        return index;
    }

    bool AttachMeshes(std::string& error) {
        for (size_t frame = 0; frame < model.frames.size(); ++frame) {
            const int atomic = atomics[frame];
            if (atomic < 0) {
                continue;
            }
            const SourceAtomic& source = model.atomics[static_cast<size_t>(atomic)];
            const SourceGeometry& geometry = model.geometries[static_cast<size_t>(source.geometry)];
            const std::string& name = model.frames[frame].name;
            int mesh = -1;
            if (!BuildGeometryMesh(document, materials, geometry, source, name, notes, mesh,
                                   error)) {
                return false;
            }
            document.nodes[static_cast<size_t>(nodes[frame])].mesh = mesh;
            if (atomic == effectAtomic) {
                BuildObjectEffects(document, geometry.effects, root, "mesh " + name, notes);
            } else if (!geometry.effects.empty()) {
                notes.push_back("mesh " + name + ": 2dfx dropped; the engine reads only those of " +
                                "the last atomic with 2dfx");
            }
            if (geometry.breakable.present) {
                notes.push_back("mesh " + name + ": breakable fragment mesh is not converted");
            }
        }
        std::vector<int> meshNodes;
        for (const SourceAtomic& atomic : model.atomics) {
            meshNodes.push_back(nodes[static_cast<size_t>(atomic.frame)]);
        }
        const std::vector<int> remap = OrderAtomicNodes(document, meshNodes);
        root = remap[static_cast<size_t>(root)];
        return true;
    }

    const SourceModel& model;
    MaterialBuilder& materials;
    gltf::Document& document;
    std::vector<std::string>& notes;
    std::vector<std::vector<int>> children;
    std::vector<int> atomics;
    int effectAtomic;
    const std::vector<FramePlan>* plans = nullptr;
    std::vector<int> nodes;
    int root = -1;
};

}

bool BuildVehicleScene(const SourceModel& model, vehicle::VehicleClass vehicleClass,
                       const std::string& modelName, MaterialBuilder& materials,
                       gltf::Document& document, std::vector<std::string>& notes,
                       std::string& error) {
    std::vector<FramePlan> plans;
    if (!PlanFrames(model, vehicleClass, modelName, plans, notes, error)) {
        return false;
    }
    SceneBuilder builder(model, materials, document, notes);
    if (!builder.Build(plans, error)) {
        return false;
    }
    if (!model.hasCollision) {
        notes.push_back("the DFF has no collision model; vehicles require one");
    } else if (!BuildCollision(document, model.collision, builder.Root(), notes, error)) {
        return false;
    }
    document.sceneName = modelName;
    document.sceneNodes = {builder.Root()};
    return true;
}

}
