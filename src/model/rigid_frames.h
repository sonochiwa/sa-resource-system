#pragma once

#include "model/gltf_document.h"
#include "model/transform.h"

#include <string>
#include <vector>

// Frames the loader gives only a position and a rotation because the engine
// rebuilds or discards their matrix (format.md 5.2). Every other frame keeps
// its node's full transform, as a DFF frame would.
namespace model {

enum class RigidReason {
    // A vehicle part's frame: the engine turns moving parts by writing a
    // rotation into their matrix. Scale and shear go into the part's meshes.
    kVehiclePart,
    // A mesh of a damageable part or of the main wheel: the engine moves it
    // onto the part frame and drops its own frame. Its whole transform goes
    // into the mesh.
    kCollapsedMember,
    // An upgrade mount: the engine reads its position and rotation only.
    kUpgradeMount,
    // A frame of an animated object: the animation writes a rotation and a
    // position into it. Scale and shear go into its meshes.
    kAnimatedObject,
    // A ped or clothing joint: bone matrices come from animation rotations and
    // positions. Scale and shear of the joint are dropped.
    kJoint,
};

struct RigidNode {
    const cgltf_node* node;
    RigidReason reason;
};

// What happens to the scale and shear of such a node and why, for the
// validator and the log.
const char* RigidReasonText(RigidReason reason);

// Records the node when the transform the rule makes rigid (relative to the
// model root, or to the parent joint for joints) has scale, shear or
// mirroring beyond float noise (IsRigid).
void NoteRigid(const cgltf_node* node, const Mat4& world, RigidReason reason,
               std::vector<RigidNode>& rigid);

// The matrix of a frame the engine rebuilds: the transform itself when it is
// a rotation within float noise, so authored data stays as it is, else its
// rigid part, the node recorded.
Mat4 RigidFrame(const cgltf_node* node, const Mat4& world, RigidReason reason,
                std::vector<RigidNode>& rigid);

// One log line per recorded node; validate reports them itself.
void LogRigid(const std::string& modelName, const std::vector<RigidNode>& rigid);

}  // namespace model
