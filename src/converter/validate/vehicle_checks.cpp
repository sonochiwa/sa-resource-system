#include "converter/validate/vehicle_checks.h"

#include "converter/validate/collision_checks.h"
#include "converter/validate/schema_text.h"
#include "registry/vehicle_ide_line.h"
#include "vehicle/frame_names.h"

#include <algorithm>
#include <set>

namespace validate {
namespace {

using vehicle::VehicleClass;

constexpr size_t kMaxExtras = 6;
// CVehicleModelInfo::m_anRemapTxds holds four paintjobs.
constexpr size_t kMaxPaintjobs = 4;
constexpr size_t kMaxColourCombinations = 8;

bool NeedsFourWheels(VehicleClass c) {
    return c == VehicleClass::kAutomobile || c == VehicleClass::kMonsterTruck ||
           c == VehicleClass::kQuad || c == VehicleClass::kTrailer;
}

bool WantsFourWheels(VehicleClass c) {
    return c == VehicleClass::kHeli || c == VehicleClass::kPlane;
}

bool IsTwoWheeler(VehicleClass c) {
    return c == VehicleClass::kBike || c == VehicleClass::kBmx;
}

std::string Describe(const model::NodeExtras& extras) {
    std::string text = "role " + extras.role;
    text += extras.side.empty() ? "" : " side " + extras.side;
    text += extras.index == 0 ? "" : " index " + std::to_string(extras.index);
    text += extras.motion.empty() ? "" : " motion " + extras.motion;
    return text;
}

std::string ClassRoles(VehicleClass vehicleClass) {
    std::vector<std::string> roles;
    for (const vehicle::PivotEntry& entry : vehicle::Pivots(vehicleClass)) {
        if (std::find(roles.begin(), roles.end(), entry.role) == roles.end()) {
            roles.push_back(entry.role);
        }
    }
    roles.push_back("dummy");
    if (vehicle::HasExtras(vehicleClass)) {
        roles.push_back("extra");
    }
    if (vehicle::UpgradeMounts(vehicleClass).count > 0) {
        roles.push_back("upgradeMount");
    }
    return Join(roles, ", ");
}

// True when the role exists in the class table; reports it otherwise.
bool CheckRole(const GlbCheck& glb, VehicleClass vehicleClass, const std::string& className,
               const cgltf_node* node) {
    const model::NodeExtras& extras = glb.Document().Node(node);
    std::string frame;
    if (extras.role.empty() || extras.role == "root" ||
        vehicle::RoleFrameName(vehicleClass, extras, frame)) {
        return true;
    }
    std::vector<std::string> offered;
    if (extras.role == "dummy") {
        for (const vehicle::DummyEntry& entry : vehicle::Dummies(vehicleClass)) {
            offered.push_back(entry.dummy);
        }
        glb.Out().Error(glb.Node(node), "dummy " + extras.dummy + " is not a position of " +
                                            className,
                        "use one of: " + Join(offered, ", "));
    } else if (extras.role == "upgradeMount") {
        for (const vehicle::UpgradeMountEntry& entry : vehicle::UpgradeMounts(vehicleClass)) {
            offered.push_back(std::string(entry.slot) + (entry.damaged ? " (damaged)" : ""));
        }
        glb.Out().Error(glb.Node(node),
                        "upgrade mount " + extras.upgradeSlot + " is not available on " +
                            className,
                        offered.empty() ? "upgrade mounts exist on automobiles only"
                                        : "use one of: " + Join(offered, ", "));
    } else if (extras.role == "extra") {
        glb.Out().Error(glb.Node(node), className + " has no extras (extra1..extra6)",
                        "remove the extra role");
    } else {
        const std::string combinations = OfferedCombinations(vehicleClass, extras.role);
        glb.Out().Error(glb.Node(node),
                        Describe(extras) + " is not in the " + className + " class table",
                        combinations.empty() ? "roles of " + className + ": " +
                                                   ClassRoles(vehicleClass)
                                             : "for " + extras.role + " use " + combinations);
    }
    return false;
}

const vehicle::PivotEntry* EntryOf(const GlbCheck& glb, VehicleClass vehicleClass,
                                   const vehicle::TreeNode& node) {
    return vehicle::FindPivot(vehicleClass, glb.Document().Node(node.node));
}

void CheckRequiredParts(const GlbCheck& glb, VehicleClass vehicleClass,
                        const std::string& className, const vehicle::VehicleTree& tree) {
    std::set<std::string> present;
    bool mainWheelMesh = false;
    const vehicle::PivotEntry* mainWheel = nullptr;
    for (const auto& [key, pivot] : tree.pivots) {
        const vehicle::PivotEntry* entry =
            EntryOf(glb, vehicleClass, tree.nodes[static_cast<size_t>(pivot)]);
        if (entry) {
            present.insert(std::string(entry->role) + ":" + entry->side);
            mainWheel = entry->mainWheel ? entry : mainWheel;
        }
    }
    for (const vehicle::TreeNode& node : tree.nodes) {
        if (mainWheel && node.owner >= 0 && node.node->mesh &&
            EntryOf(glb, vehicleClass, tree.nodes[static_cast<size_t>(node.owner)]) == mainWheel) {
            mainWheelMesh = true;
        }
    }
    // Boats have no chassis: their ID 1 is the moving part.
    for (const vehicle::PivotEntry& entry : vehicle::Pivots(vehicleClass)) {
        if (entry.id == 1 && std::string(entry.role) == "chassis" &&
            present.count("chassis:") == 0) {
            glb.Out().Error(glb.File(), className + " without a chassis",
                            "mark the body node with role chassis");
        }
    }
    const char* const wheels[] = {"lf", "lr", "rf", "rr"};
    for (const char* side : wheels) {
        if ((NeedsFourWheels(vehicleClass) || WantsFourWheels(vehicleClass)) &&
            present.count(std::string("wheel:") + side) == 0) {
            const std::string message = className + " without wheel " + side;
            const std::string fix = "add an empty or mesh node with role wheel side " +
                                    std::string(side) + " at the wheel centre";
            NeedsFourWheels(vehicleClass) ? glb.Out().Error(glb.File(), message, fix)
                                          : glb.Out().Warning(glb.File(), message, fix);
        }
    }
    for (const char* side : {"front", "rear"}) {
        if (IsTwoWheeler(vehicleClass) && present.count(std::string("wheel:") + side) == 0) {
            glb.Out().Error(glb.File(), className + " without wheel " + side,
                            std::string("add a node with role wheel side ") + side);
        }
    }
    if (mainWheel && NeedsFourWheels(vehicleClass) && !mainWheelMesh) {
        glb.Out().Error(glb.File(), std::string("the main wheel (wheel ") + mainWheel->side +
                                        ") has no mesh; the engine clones it onto every wheel",
                        "put the wheel mesh on the wheel rf node or below it");
    }
}

// Collapsed parts (damageable, main wheel) put every member at the pivot, so
// another role node of the part must sit where the pivot sits; elsewhere a
// role node keeps its own frame.
void CheckPivotAgreement(const GlbCheck& glb, VehicleClass vehicleClass,
                         const vehicle::VehicleTree& tree, size_t index) {
    const vehicle::TreeNode& node = tree.nodes[index];
    const model::NodeExtras& gtasa = glb.Document().Node(node.node);
    const vehicle::PivotEntry* entry = vehicle::FindPivot(vehicleClass, gtasa);
    if (node.kind != vehicle::NodeKind::kPart || !entry ||
        !(entry->damageable || entry->mainWheel)) {
        return;
    }
    const auto found = tree.pivots.find(vehicle::PartKey(gtasa));
    if (found == tree.pivots.end() || found->second == static_cast<int>(index)) {
        return;
    }
    // Position and rotation only: scale goes into the meshes (format.md 5.2).
    const vehicle::TreeNode& pivot = tree.nodes[static_cast<size_t>(found->second)];
    if (!model::NearlyEqual(model::RigidPart(node.world), model::RigidPart(pivot.world))) {
        glb.Out().Warning(glb.Node(node.node),
                          "differs from the part's pivot " + glb.Node(pivot.node) +
                              " by more than 1 mm or 0.01 degrees; the engine draws it at the "
                              "pivot",
                          "give all nodes of one part the same origin and rotation");
    }
}

void CheckPartNodes(const GlbCheck& glb, VehicleClass vehicleClass,
                    const vehicle::VehicleTree& tree) {
    size_t extras = 0;
    for (size_t i = 1; i < tree.nodes.size(); ++i) {
        const vehicle::TreeNode& node = tree.nodes[i];
        const model::NodeExtras& gtasa = glb.Document().Node(node.node);
        extras += node.kind == vehicle::NodeKind::kExtra;
        const model::Vec3 origin = {node.world.m[12], node.world.m[13], node.world.m[14]};
        if (node.kind == vehicle::NodeKind::kDummy && origin.x == 0.0f && origin.y == 0.0f &&
            origin.z == 0.0f) {
            glb.Out().Warning(glb.Node(node.node), "dummy at exactly (0, 0, 0); the engine "
                                                   "treats it as absent",
                              "move the dummy to its position");
        }
        const bool marker = node.kind == vehicle::NodeKind::kDummy ||
                            node.kind == vehicle::NodeKind::kMount;
        const bool below = node.owner >= 0 &&
                           (tree.nodes[static_cast<size_t>(node.owner)].kind ==
                                vehicle::NodeKind::kDummy ||
                            tree.nodes[static_cast<size_t>(node.owner)].kind ==
                                vehicle::NodeKind::kMount);
        if (node.node->mesh && (marker || below)) {
            glb.Out().Warning(glb.Node(node.node), "meshes on dummies and upgrade mounts are "
                                                   "ignored",
                              "move the mesh to a part, or delete it");
        }
        if (gtasa.renderPath == "alpha" && !vehicle::UsesAlphaPrefix(vehicleClass)) {
            glb.Out().Warning(glb.Node(node.node), "renderPath alpha has no effect on this "
                                                   "vehicle class");
        }
        CheckPivotAgreement(glb, vehicleClass, tree, i);
    }
    if (extras > kMaxExtras) {
        glb.Out().Error(glb.File(), std::to_string(extras) + " extras; at most 6",
                        "remove extras or merge them");
    }
}

void CheckEffectsOnParts(const GlbCheck& glb, VehicleClass vehicleClass) {
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        const model::NodeExtras& extras = glb.Document().Node(node);
        const cgltf_node* owner = glb.RoleAncestor(node);
        if (!glb.InModel(node) || !(extras.effect || extras.corona) || !owner) {
            continue;
        }
        const vehicle::PivotEntry* entry = vehicle::FindPivot(vehicleClass,
                                                              glb.Document().Node(owner));
        if (entry && entry->id != 1) {
            glb.Out().Warning(glb.Node(node), "2dfx are merged into the vehicle body and do not "
                                              "follow " + glb.Node(owner),
                              "parent the effect to the chassis or the root");
        }
    }
}

// The 2dfx types a vehicle carries to no use (format.md 7.1). Lights, sun
// glare and particles act and follow the vehicle. CEntity::CreateEffects
// (0x533790) places an entrance (0x533A8D) or escalator (0x533B8B) once,
// where the vehicle is when its RwObject is created, and puts a road sign's
// frame at the effect position alone (0x53394F), which
// CCustomRoadsignMgr::RenderRoadsignAtomic (0x6FF350) draws as is. Peds find
// attractors on buildings and objects (the sector scan at 0x6063D2 and
// 0x6063EF, CWorld::FindObjectsInRange at 0x600356 and 0x6159C7), interiors
// come from buildings (InteriorManager_c::GetVisibleEffects, 0x598DCA),
// trigger points from objects (the script command at 0x473643) and cover
// points from buildings (CCover::FindCoverPointsForThisBuilding, 0x699120).
struct UnusedEffect {
    const char* type;
    const char* message;
    const char* hint;
};

constexpr UnusedEffect kUnusedVehicleEffects[] = {
    {"attractor", "an attractor on a vehicle is never used: peds look for attractors on "
                  "buildings and objects only",
     "move the attractor to a map object, or delete it"},
    {"interior", "an interior on a vehicle is never used: the game looks for interiors on "
                 "buildings only",
     "move the interior to a building, or delete it"},
    {"triggerPoint", "a trigger point on a vehicle is never used: scripts read trigger points "
                     "of objects only",
     "move the trigger point to a map object, or delete it"},
    {"cover", "a cover point on a vehicle is never used: the game reads cover points of "
              "buildings only",
     "move the cover point to a building, or delete it"},
    {"enex", "an entrance on a vehicle is placed once where the vehicle is created and does "
             "not follow it",
     "move the entrance to a map object, or delete it"},
    {"escalator", "an escalator on a vehicle is placed once where the vehicle is created and "
                  "does not follow it",
     "move the escalator to a map object, or delete it"},
    {"roadsign", "a road sign on a vehicle is drawn at its effect position read as world "
                 "coordinates and does not follow the vehicle",
     "move the road sign to a map object, or delete it"},
};

void CheckUnusedEffects(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        const core::JsonValue* gtasa = glb.NodeGtasa(node);
        const core::JsonValue* effect = gtasa ? gtasa->Find("effect") : nullptr;
        if (!glb.InModel(node) || !effect) {
            continue;
        }
        const std::string type = effect->StringOr("type", "");
        for (const UnusedEffect& unused : kUnusedVehicleEffects) {
            if (type == unused.type) {
                glb.Out().Warning(glb.Node(node), unused.message, unused.hint);
            }
        }
    }
}

void CheckPaint(const GlbCheck& glb) {
    const cgltf_data& data = glb.Data();
    if (data.variants_count > kMaxPaintjobs) {
        glb.Out().Error(glb.File(), std::to_string(data.variants_count) +
                                        " paintjob variants; the engine keeps 4",
                        "remove material variants beyond the fourth");
    }
    bool paint = false;
    for (cgltf_size i = 0; i < data.materials_count; ++i) {
        paint = paint || !glb.Document().Material(&data.materials[i]).paint.empty();
    }
    const core::JsonValue* asset = glb.AssetData();
    const core::JsonValue* colors = asset ? asset->Find("colors") : nullptr;
    const size_t combinations = colors ? colors->Items().size() : 0;
    if (paint && combinations == 0) {
        glb.Out().Warning(glb.File(), "paint materials but no colors in the root data; the car "
                                      "spawns in palette colour 0",
                          "add colour combinations to the root node's colors");
    }
    if (combinations > kMaxColourCombinations) {
        glb.Out().Warning(glb.Node(glb.Root()), std::to_string(combinations) +
                                                    " colour combinations in colors; the engine "
                                                    "uses the first 8",
                          "remove the combinations after the eighth");
    }
}

}  // namespace

std::string OfferedCombinations(VehicleClass vehicleClass, const std::string& role) {
    std::vector<std::string> combinations;
    for (const vehicle::PivotEntry& entry : vehicle::Pivots(vehicleClass)) {
        if (role != entry.role) {
            continue;
        }
        std::vector<std::string> parts;
        if (entry.side[0] != '\0') {
            parts.push_back(std::string("side ") + entry.side);
        }
        if (entry.index != 0) {
            parts.push_back("index " + std::to_string(entry.index));
        }
        if (entry.motion[0] != '\0') {
            parts.push_back(std::string("motion ") + entry.motion);
        }
        combinations.push_back(parts.empty() ? "no side or index" : Join(parts, " "));
    }
    return Join(combinations, ", ");
}

void CheckVehicle(const GlbCheck& glb) {
    const core::JsonValue* asset = glb.AssetData();
    const std::string className = asset ? asset->StringOr("vehicleType", "") : "";
    const std::string gameName = asset ? asset->StringOr("gameName", "") : "";
    std::string column;
    std::string nameError;
    // The IDE line splits its columns at spaces (registry/vehicle_ide_line.h).
    if (registry::IdeGameName(gameName, column, nameError) && column != gameName) {
        glb.Out().Info(glb.Node(glb.Root()), "gameName \"" + gameName +
                                                 "\" goes into the IDE line as " + column +
                                                 ", which the game reads back with spaces");
    }
    VehicleClass vehicleClass = VehicleClass::kAutomobile;
    if (!vehicle::ClassFromVehicleType(className, vehicleClass) || !glb.Root()) {
        return;
    }
    bool rolesValid = true;
    const cgltf_data& data = glb.Data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        if (glb.InModel(&data.nodes[i])) {
            rolesValid = CheckRole(glb, vehicleClass, className, &data.nodes[i]) && rolesValid;
        }
    }
    CheckPaint(glb);
    CheckUnusedEffects(glb);
    if (CountCollisionNodes(glb) == 0) {
        glb.Out().Error(glb.File(), "the vehicle has no collision",
                        "add collision spheres, boxes or a collision mesh (nodes with a "
                        "collision object)");
    }
    vehicle::VehicleTree tree;
    std::string error;
    if (!vehicle::BuildVehicleTree(glb.Document(), vehicleClass, tree, error)) {
        if (rolesValid) {
            glb.Out().Error(glb.File(), "the loader rejects the vehicle: " + error);
        }
        return;
    }
    CheckRequiredParts(glb, vehicleClass, className, tree);
    CheckPartNodes(glb, vehicleClass, tree);
    CheckEffectsOnParts(glb, vehicleClass);
    CheckVehiclePlan(glb, vehicleClass, tree);
}

}  // namespace validate
