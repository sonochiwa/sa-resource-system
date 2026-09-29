#include "model/rigid_frames.h"

#include "core/log.h"

namespace model {

const char* RigidReasonText(RigidReason reason) {
    switch (reason) {
    case RigidReason::kVehiclePart:
        return "scale and shear of a vehicle part are baked into its meshes: the engine turns "
               "moving parts by writing a rotation into their frame";
    case RigidReason::kCollapsedMember:
        return "scale and shear are baked into the mesh: the engine moves the meshes of "
               "damageable parts and of the main wheel onto the part frame";
    case RigidReason::kUpgradeMount:
        return "scale and shear of an upgrade mount are dropped: the engine reads only its "
               "position and rotation";
    case RigidReason::kAnimatedObject:
        return "scale and shear are baked into the meshes: the animation writes a rotation "
               "and a position into every frame of an animated object";
    case RigidReason::kJoint:
        return "joint scale and shear are dropped: the engine builds bone matrices from "
               "animation rotations and positions";
    }
    return "";
}

void NoteRigid(const cgltf_node* node, const Mat4& world, RigidReason reason,
               std::vector<RigidNode>& rigid) {
    if (!IsRigid(world)) {
        rigid.push_back({node, reason});
    }
}

Mat4 RigidFrame(const cgltf_node* node, const Mat4& world, RigidReason reason,
                std::vector<RigidNode>& rigid) {
    if (IsRigid(world)) {
        return world;
    }
    rigid.push_back({node, reason});
    return RigidPart(world);
}

void LogRigid(const std::string& modelName, const std::vector<RigidNode>& rigid) {
    for (const RigidNode& entry : rigid) {
        core::Log("%s: node %s: %s", modelName.c_str(),
                  entry.node && entry.node->name ? entry.node->name : "",
                  RigidReasonText(entry.reason));
    }
}

}  // namespace model
