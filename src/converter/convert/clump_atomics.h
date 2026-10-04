#pragma once

#include "converter/convert/dff_model.h"
#include "converter/gltf/gltf_document.h"

#include <string>
#include <vector>

namespace convert {

// Where an atomic of a clump goes in the glb.
struct AtomicNode {
    // The mesh sits on the node of the atomic's frame.
    bool onFrame = false;
    // Otherwise the node of its own below the frame's node.
    std::string name;
    // That node is a frame of its own at identity below the atomic's frame.
    bool newFrame = false;
};

// The glb layout of a clump's atomics under the frame rule of format.md 5.3.
// The first unskinned atomic of a frame that is no joint sits on the frame's
// node. A skinned atomic, and every atomic of a joint, gets a mesh-only node
// below the frame's node, which the loader gives back to the frame. A further
// unskinned atomic of any other frame gets a node that becomes a frame at
// identity below it, since a glTF node holds one mesh; its name fits the 23
// characters of a frame name. `joints` flags the frames that are skin
// joints; `modelName` stands in for an unnamed frame.
std::vector<AtomicNode> PlaceClumpAtomics(const SourceModel& model, const std::vector<bool>& joints,
                                          const std::string& modelName);

// Moves the mesh nodes of the atomics, given in atomic stream order, into
// that order within the nodes array, the order the loader adds atomics to
// the clump in (format.md 5.3); the other nodes and the node tree stay as
// they are. Returns the new index of every node.
std::vector<int> OrderAtomicNodes(gltf::Document& document, const std::vector<int>& meshNodes);

}
