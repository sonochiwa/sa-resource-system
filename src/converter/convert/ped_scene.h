#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/material_builder.h"
#include "converter/gltf/gltf_document.h"

#include <string>
#include <vector>

namespace convert {

// The skeleton of a skinned DFF: the frame that carries the HAnim hierarchy
// and, per hierarchy node, the frame with its bone ID.
struct PedSkeletonFrames {
    int hierarchyFrame = -1;
    std::vector<int> nodeFrames;
};

// Checks that the DFF is a ped the format can hold (format.md 8.1): one
// skinned atomic, every frame but the clump root a bone, the hierarchy's
// node IDs exactly the stock 32, each on one frame.
bool ReadPedSkeleton(const SourceModel& model, PedSkeletonFrames& skeleton, std::string& error);

// Builds the glTF scene of a ped DFF: the root node (the clump root frame),
// one joint node per bone frame in frame-list order with its boneId and rest
// transform, and the skinned mesh on a node below the joint whose frame
// holds the atomic. The skin lists the joints in HAnim order, so JOINTS_0
// holds the DFF's bone indices, and the inverse bind matrices are the DFF's
// in glTF axes. Notes list what the loader rebuilds instead of reading.
bool BuildPedScene(const SourceModel& model, const std::string& modelName,
                   MaterialBuilder& materials, gltf::Document& document,
                   std::vector<std::string>& notes, std::string& error);

}
