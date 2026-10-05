#include "converter/convert/object_scene.h"

#include "converter/ascii_text.h"
#include "converter/convert/clump_atomics.h"
#include "converter/convert/collision_builder.h"
#include "converter/convert/mesh_builder.h"
#include "converter/convert/object_breakable.h"
#include "converter/convert/object_effects.h"
#include "converter/convert/transform.h"
#include "converter/json_writer.h"

namespace convert {

namespace {

constexpr int kFormatVersion = 1;
constexpr double kIdentityTolerance = 1e-6;

struct WeaponFrame {
    const char* name;
    const char* role;
    const char* side;
};

// Frames the engine finds by name on weapon clumps (format.md 6.3).
constexpr WeaponFrame kWeaponFrames[] = {
    {"gunflash", "muzzleFlash", ""},
    {"minigun2", "spinningBarrel", ""},
    {"jetball1", "jetpackNozzle", "left"},
    {"jetball2", "jetpackNozzle", "right"},
};

bool EndsWithDamage(const std::string& name) {
    return name.size() >= 4 && name.compare(name.size() - 4, 4, "_dam") == 0;
}

std::string RootExtras(const formats::ColModel* collision) {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.StringField("role", "root");
    json.IntField("formatVersion", kFormatVersion);
    if (collision != nullptr) {
        WriteCollisionBounds(json, *collision);
    }
    json.EndObject();
    json.EndObject();
    return json.Text();
}

bool AddMesh(gltf::Document& document, MaterialBuilder& materials, const SourceModel& model,
             int atomicIndex, const SourceGeometry& geometry, const std::string& name,
             std::vector<std::string>& notes, int& mesh, std::string& error) {
    const SourceAtomic& atomic = model.atomics[static_cast<size_t>(atomicIndex)];
    return BuildGeometryMesh(document, materials, geometry, atomic, name, notes, mesh, error);
}

bool AddCollision(gltf::Document& document, const formats::ColModel* collision, int root,
                  std::vector<std::string>& notes, std::string& error) {
    return collision == nullptr || BuildCollision(document, *collision, root, notes, error);
}

// CBaseModelInfo::Get2dEffect (0x4C4C70) reads the 2dfx of the model's atomic,
// or of one clump atomic (CClumpModelInfo::SetClump, 0x4C4F70); a damaged
// atomic's are never counted (CDamageAtomicModelInfo::SetDamagedAtomic,
// 0x4C48D0).
void NoteDroppedEffects(const SourceGeometry& geometry, const std::string& name,
                        std::vector<std::string>& notes) {
    if (!geometry.effects.empty()) {
        notes.push_back("mesh " + name + ": " + std::to_string(geometry.effects.size()) +
                        " 2dfx dropped; the engine reads the effects of the model's atomic only");
    }
}

// The game reads the HAnim data of a clump only through a skin: it binds the
// animations of a clump without one by frame name (format.md 9.2).
void NoteDroppedHAnim(const SourceModel& model, std::vector<std::string>& notes) {
    size_t frames = 0;
    size_t nodes = 0;
    for (const SourceFrame& frame : model.frames) {
        frames += frame.hasHAnim ? 1 : 0;
        nodes += frame.hasHAnim ? frame.hanim.nodes.size() : 0;
    }
    if (frames > 0) {
        notes.push_back("HAnim data of " + std::to_string(frames) + " frames (a hierarchy of " +
                        std::to_string(nodes) + " nodes) dropped; the game never reads it on a "
                        "clump without skin");
    }
}

// The glTF node of an atomic model's damaged atomic, below the root.
int AddDamagedNode(gltf::Document& document, int root, const std::string& name, int mesh) {
    gltf::Node node;
    node.name = name;
    node.mesh = mesh;
    node.extras = R"({"gtasa":{"state":"damaged"}})";
    const int index = document.AddNode(std::move(node));
    document.nodes[static_cast<size_t>(root)].children.push_back(index);
    return index;
}

// World transform of a frame: the product of the frame matrices up to the root.
Matrix4 FrameWorld(const SourceModel& model, int frame) {
    Matrix4 world;
    for (int current = frame; current >= 0;
         current = model.frames[static_cast<size_t>(current)].parent) {
        world = Multiply(FromRwFrame(model.frames[static_cast<size_t>(current)].matrix), world);
    }
    return world;
}

}

AtomicSelection SelectAtomics(const SourceModel& model) {
    AtomicSelection selection;
    for (size_t i = 0; i < model.atomics.size(); ++i) {
        const int frame = model.atomics[i].frame;
        const bool damaged = frame >= 0 &&
                             EndsWithDamage(model.frames[static_cast<size_t>(frame)].name);
        int& slot = damaged ? selection.damaged : selection.main;
        if (slot < 0) {
            slot = static_cast<int>(i);
        }
    }
    return selection;
}

bool AddObjectCollision(gltf::Document& document, const formats::ColModel* collision,
                        std::vector<std::string>& notes, std::string& error) {
    if (collision == nullptr) {
        return true;
    }
    const std::string plainRoot = RootExtras(nullptr);
    for (size_t i = 0; i < document.nodes.size(); ++i) {
        if (document.nodes[i].extras == plainRoot) {
            document.nodes[i].extras = RootExtras(collision);
            return AddCollision(document, collision, static_cast<int>(i), notes, error);
        }
    }
    error = "the scene has no root node for the collision";
    return false;
}

bool WeaponRole(const std::string& frameName, std::string& role, std::string& side) {
    const std::string lower = ToLowerAscii(frameName);
    for (const WeaponFrame& frame : kWeaponFrames) {
        if (lower == frame.name) {
            role = frame.role;
            side = frame.side;
            return true;
        }
    }
    return false;
}

bool BuildAtomicObjectScene(const SourceModel& model, const ModelDefinition& definition,
                            const formats::ColModel* collision, MaterialBuilder& materials,
                            const TextureBinder& textures, gltf::Document& document,
                            std::vector<std::string>& notes, std::string& error) {
    const AtomicSelection selection = SelectAtomics(model);
    if (selection.main < 0) {
        error = "the DFF has no atomic without the _dam suffix";
        return false;
    }
    // CFileLoader::SetRelatedModelInfoCB (0x537150) hands every atomic to
    // SetAtomic or SetDamagedAtomic, which keep the last one given; the clump
    // lists its atomics in reverse stream order, so the model keeps the first
    // of each kind in the file.
    for (size_t i = 0; i < model.atomics.size(); ++i) {
        const int index = static_cast<int>(i);
        if (index != selection.main && index != selection.damaged) {
            const int frame = model.atomics[i].frame;
            notes.push_back("atomic " + std::to_string(i) + " (" +
                            model.frames[static_cast<size_t>(frame)].name +
                            ") dropped; the engine keeps the first atomic of each kind");
        }
    }
    const bool damageable = (definition.flags & kIdeFlagDamageable) != 0;
    gltf::Node rootNode;
    rootNode.name = definition.name;
    rootNode.extras = RootExtras(collision);
    const int root = document.AddNode(std::move(rootNode));

    const SourceAtomic& mainAtomic = model.atomics[static_cast<size_t>(selection.main)];
    SourceGeometry geometry = model.geometries[static_cast<size_t>(mainAtomic.geometry)];
    if ((definition.flags & kIdeFlagTag) != 0) {
        if (geometry.materials.size() > 1) {
            geometry.materials[1].tagLayer = true;
        } else {
            notes.push_back("tag model with fewer than two materials; no tagLayer");
        }
    }
    if (!IsIdentity(FrameWorld(model, mainAtomic.frame), kIdentityTolerance)) {
        notes.push_back("frame transform of the atomic dropped; the engine gives the atomic a "
                        "frame of its own");
    }
    int mesh = -1;
    if (!AddMesh(document, materials, model, selection.main, geometry, definition.name, notes,
                 mesh, error)) {
        return false;
    }
    document.nodes[static_cast<size_t>(root)].mesh = mesh;
    if (geometry.breakable.present &&
        !BuildBreakable(document, materials, textures, geometry.breakable, root,
                        "mesh " + definition.name, notes, error)) {
        return false;
    }
    BuildObjectEffects(document, geometry.effects, root, "mesh " + definition.name, notes);

    if (selection.damaged >= 0 && !damageable) {
        notes.push_back("damaged atomic dropped; the IDE line lacks the damageable flag");
    } else if (selection.damaged >= 0) {
        const SourceAtomic& damagedAtomic = model.atomics[static_cast<size_t>(selection.damaged)];
        const SourceGeometry& damagedGeometry =
            model.geometries[static_cast<size_t>(damagedAtomic.geometry)];
        const std::string name = model.frames[static_cast<size_t>(damagedAtomic.frame)].name;
        int damagedMesh = -1;
        if (!AddMesh(document, materials, model, selection.damaged, damagedGeometry, name, notes,
                     damagedMesh, error)) {
            return false;
        }
        const int damagedNode = AddDamagedNode(document, root, name, damagedMesh);
        if (damagedGeometry.breakable.present &&
            !BuildBreakable(document, materials, textures, damagedGeometry.breakable,
                            damagedNode, "mesh " + name, notes, error)) {
            return false;
        }
        NoteDroppedEffects(damagedGeometry, name, notes);
    } else if (damageable) {
        notes.push_back("the IDE line sets the damageable flag but the DFF has no _dam atomic");
    }
    if (!AddCollision(document, collision, root, notes, error)) {
        return false;
    }
    document.sceneName = definition.name;
    document.sceneNodes = {root};
    return true;
}

namespace {

class ClumpScene {
public:
    ClumpScene(const SourceModel& source, const ModelDefinition& object, MaterialBuilder& builder,
               gltf::Document& target, std::vector<std::string>& messages)
        : model(source), definition(object), materials(builder), document(target),
          notes(messages), children(model.frames.size()) {
        for (size_t i = 0; i < model.frames.size(); ++i) {
            const int parent = model.frames[i].parent;
            if (parent >= 0 && static_cast<size_t>(parent) < model.frames.size()) {
                children[static_cast<size_t>(parent)].push_back(static_cast<int>(i));
            } else {
                roots.push_back(static_cast<int>(i));
            }
        }
    }

    bool Build(const formats::ColModel* collision, std::string& error) {
        if (roots.empty()) {
            error = "the DFF has no root frame";
            return false;
        }
        nodes.assign(model.frames.size(), -1);
        root = AddFrame(roots[0], true, collision);
        for (size_t i = 1; i < roots.size(); ++i) {
            notes.push_back("frame " + model.frames[static_cast<size_t>(roots[i])].name +
                            " is a second root; written below the first");
            document.nodes[static_cast<size_t>(root)].children.push_back(
                AddFrame(roots[i], false, nullptr));
        }
        if (!AttachMeshes(error)) {
            return false;
        }
        return AddCollision(document, collision, root, notes, error);
    }

    int Root() const { return root; }

private:
    // Every node is a frame (format.md 5.3); only weapon role frames carry
    // GTA data.
    std::string FrameExtras(const std::string& name) const {
        std::string role;
        std::string side;
        if (definition.kind != ObjectKind::Weapon || !WeaponRole(name, role, side)) {
            return std::string();
        }
        JsonWriter json(true);
        json.BeginObject();
        json.BeginObjectField("gtasa");
        json.StringField("role", role);
        if (!side.empty()) {
            json.StringField("side", side);
        }
        json.EndObject();
        json.EndObject();
        return json.Text();
    }

    int AddFrame(int frame, bool isRoot, const formats::ColModel* collision) {
        const SourceFrame& source = model.frames[static_cast<size_t>(frame)];
        gltf::Node node;
        node.name = source.name;
        const Matrix4 local = FromRwFrame(source.matrix);
        if (isRoot) {
            node.extras = RootExtras(collision);
            if (!IsIdentity(local, kIdentityTolerance)) {
                notes.push_back("root frame transform dropped; the entity places the clump root");
            }
        } else {
            node.extras = FrameExtras(source.name);
            SetNodeTransform(GtaToGltf(local), node);
        }
        const int index = document.AddNode(std::move(node));
        nodes[static_cast<size_t>(frame)] = index;
        for (int child : children[static_cast<size_t>(frame)]) {
            const int childNode = AddFrame(child, false, nullptr);
            document.nodes[static_cast<size_t>(index)].children.push_back(childNode);
        }
        return index;
    }

    // CClumpModelInfo::SetClump reads the 2dfx of the first atomic with any in
    // the clump's list; RpClumpAddAtomic prepends, so that is the last such
    // atomic in stream order.
    int EffectAtomic() const {
        for (size_t i = model.atomics.size(); i-- > 0;) {
            const int geometry = model.atomics[i].geometry;
            if (!model.geometries[static_cast<size_t>(geometry)].effects.empty()) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    // The mesh of a frame's first atomic sits on the frame's node; a further
    // atomic gets a child frame at identity (PlaceClumpAtomics).
    bool AttachMeshes(std::string& error) {
        const int effectAtomic = EffectAtomic();
        const std::vector<AtomicNode> placed =
            PlaceClumpAtomics(model, std::vector<bool>(model.frames.size(), false),
                              definition.name);
        std::vector<int> meshNodes;
        for (size_t a = 0; a < model.atomics.size(); ++a) {
            const size_t frame = static_cast<size_t>(model.atomics[a].frame);
            const SourceGeometry& geometry =
                model.geometries[static_cast<size_t>(model.atomics[a].geometry)];
            const std::string name =
                placed[a].onFrame ? model.frames[frame].name : placed[a].name;
            int mesh = -1;
            if (!AddMesh(document, materials, model, static_cast<int>(a), geometry, name, notes,
                         mesh, error)) {
                return false;
            }
            if (placed[a].onFrame) {
                document.nodes[static_cast<size_t>(nodes[frame])].mesh = mesh;
                meshNodes.push_back(nodes[frame]);
            } else {
                notes.push_back("frame " + model.frames[frame].name + ": atomic " +
                                std::to_string(a) + " goes on child frame " + name +
                                " at identity; a glTF node holds one mesh");
                gltf::Node node;
                node.name = name;
                node.mesh = mesh;
                const int index = document.AddNode(std::move(node));
                document.nodes[static_cast<size_t>(nodes[frame])].children.push_back(index);
                meshNodes.push_back(index);
            }
            if (static_cast<int>(a) == effectAtomic) {
                BuildObjectEffects(document, geometry.effects, root, "mesh " + name, notes);
            } else {
                NoteDroppedEffects(geometry, name, notes);
            }
            // BreakObject_c::Init (0x59E750) breaks only objects whose RW
            // object is an atomic.
            if (geometry.breakable.present) {
                notes.push_back("mesh " + name + ": breakable data of a clump model "
                                "dropped; the game breaks atomic models only");
            }
        }
        const std::vector<int> remap = OrderAtomicNodes(document, meshNodes);
        root = remap[static_cast<size_t>(root)];
        for (int& node : nodes) {
            node = node >= 0 ? remap[static_cast<size_t>(node)] : node;
        }
        return true;
    }

    const SourceModel& model;
    const ModelDefinition& definition;
    MaterialBuilder& materials;
    gltf::Document& document;
    std::vector<std::string>& notes;
    std::vector<std::vector<int>> children;
    std::vector<int> roots;
    std::vector<int> nodes;
    int root = -1;
};

}

bool BuildClumpObjectScene(const SourceModel& model, const ModelDefinition& definition,
                           const formats::ColModel* collision, MaterialBuilder& materials,
                           gltf::Document& document, std::vector<std::string>& notes,
                           std::string& error) {
    ClumpScene scene(model, definition, materials, document, notes);
    if (!scene.Build(collision, error)) {
        return false;
    }
    NoteDroppedHAnim(model, notes);
    document.sceneName = definition.name;
    document.sceneNodes = {scene.Root()};
    return true;
}

}
