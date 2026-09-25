#include "converter/convert/vehicle_scene.h"

#include "converter/convert/collision_builder.h"
#include "converter/convert/effect_builder.h"
#include "converter/convert/frame_plan.h"
#include "converter/convert/mesh_builder.h"
#include "converter/convert/transform.h"
#include "converter/json_writer.h"

namespace convert {

namespace {

constexpr int kFormatVersion = 1;
constexpr double kIdentityTolerance = 1e-6;

void WritePart(JsonWriter& json, const PartRole& part) {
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

// Every frame node carries extras.gtasa, empty for frames without a role: the
// loader drops nodes without GTA meaning, and vanilla frames such as a
// misspelled "tailights" must survive as the frames the game ignores.
std::string NodeExtras(const FramePlan& plan, const SourceModel& model) {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    WritePart(json, plan.part);
    if (plan.root) {
        json.IntField("formatVersion", kFormatVersion);
        if (model.hasCollision) {
            WriteCollisionBounds(json, model.collision);
        }
    }
    json.EndObject();
    json.EndObject();
    return json.Text();
}

class SceneBuilder {
public:
    SceneBuilder(const SourceModel& source, MaterialBuilder& builder, gltf::Document& target,
                 std::vector<std::string>& messages)
        : model(source), materials(builder), document(target), notes(messages),
          children(FrameChildren(source)), atomics(FrameAtomics(source)) {}

    bool Build(const std::vector<FramePlan>& framePlans, std::string& error) {
        plans = &framePlans;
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
        const Matrix4 local = FromRwFrame(model.frames[static_cast<size_t>(frame)].matrix);
        if (plan.root && !IsIdentity(local, kIdentityTolerance)) {
            notes.push_back("root frame transform dropped; the loader ignores it");
        }
        if (!plan.root && !plan.collapsed) {
            SetNodeTransform(GtaToGltf(local), node);
        }
        const int index = document.AddNode(std::move(node));
        nodes[static_cast<size_t>(frame)] = index;
        for (int child : children[static_cast<size_t>(frame)]) {
            if ((*plans)[static_cast<size_t>(child)].mergedIntoPivot) {
                continue;
            }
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
            const FramePlan& plan = (*plans)[frame];
            const size_t owner = plan.mergedIntoPivot ? static_cast<size_t>(plan.partFrame) : frame;
            const SourceAtomic& source = model.atomics[static_cast<size_t>(atomic)];
            const SourceGeometry& geometry = model.geometries[static_cast<size_t>(source.geometry)];
            int mesh = -1;
            if (!BuildGeometryMesh(document, materials, geometry, source, model.frames[frame].name,
                                   notes, mesh, error)) {
                return false;
            }
            document.nodes[static_cast<size_t>(nodes[owner])].mesh = mesh;
            BuildEffects(document, geometry.effects, root, "mesh " + model.frames[frame].name,
                         notes);
            if (geometry.breakable.present) {
                notes.push_back("mesh " + model.frames[frame].name +
                                ": breakable fragment mesh is not converted");
            }
        }
        return true;
    }

    const SourceModel& model;
    MaterialBuilder& materials;
    gltf::Document& document;
    std::vector<std::string>& notes;
    std::vector<std::vector<int>> children;
    std::vector<int> atomics;
    const std::vector<FramePlan>* plans = nullptr;
    std::vector<int> nodes;
    int root = -1;
};

}

bool BuildVehicleScene(const SourceModel& model, VehicleClass vehicleClass,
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
