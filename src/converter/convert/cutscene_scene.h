#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/material_builder.h"
#include "converter/gltf/gltf_document.h"

#include <string>
#include <vector>

namespace convert {

// The HAnim hierarchy of a clump model: the frame that carries the node
// table and, per node in table order, the frame with its bone ID. Empty for
// a clump without a hierarchy.
struct ClumpSkeleton {
    int hierarchyFrame = -1;
    std::vector<int> nodeFrames;
};

// Checks that the DFF is a clump the format can hold for a model loaded by
// name (cutscene models, special models without the stock ped skeleton):
// frame 0 is the clump root, every node of the HAnim hierarchy sits on
// exactly one frame, at most one geometry is skinned and its skin names the
// hierarchy's nodes, every atomic has its own geometry.
bool ReadClumpSkeleton(const SourceModel& model, ClumpSkeleton& skeleton, std::string& error);

// Per frame: whether it is a joint of the skin the scene gets.
std::vector<bool> JointFrames(const SourceModel& model, const ClumpSkeleton& skeleton);

// Builds the glTF scene of a clump (format.md 9.3): one node per frame in
// frame-list order named after the frame, the clump root with role root,
// bone frames with their boneId (-1 included) and other frames without GTA
// data; the atomics go where PlaceClumpAtomics puts them. A hierarchy becomes
// a skin whose joints are the frames in HAnim node order; the skinned mesh
// uses it, with the DFF's inverse bind matrices, and without a skinned mesh
// it has no mesh and only records the node order.
bool BuildClumpScene(const SourceModel& model, const std::string& modelName,
                     MaterialBuilder& materials, gltf::Document& document,
                     std::vector<std::string>& notes, std::string& error);

}
