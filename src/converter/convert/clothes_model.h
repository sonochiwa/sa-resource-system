#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/skin_data.h"
#include "converter/librw_session.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// A clothes item as player.img stores it: three clumps, one per body shape.
namespace convert {
// Order of the shapes in a ClothesModel and of the mesh nodes in the glb.
enum BodyShape : size_t { kShapeNormal, kShapeFat, kShapeRipped, kShapeCount };

// extras.gtasa.bodyShape values, and the atomic frame names the clothes
// builder looks the atomics up by (case-insensitively).
constexpr const char* kBodyShapeNames[kShapeCount] = {"normal", "fat", "ripped"};

struct ClothesModel {
    std::array<SourceModel, kShapeCount> shapes;
};

// The joints of a clothes clump: the frame carrying the HAnim hierarchy (the
// atomic's frame, bone 0) and the frame of every hierarchy node in node
// order, which is the skin's bone order.
struct ClothesSkeleton {
    int hierarchyFrame = -1;
    std::vector<int> nodeFrames;
};

// Splits a clothes DFF into its clumps and orders them by the name of their
// atomic's frame.
bool LoadClothesModel(LibrwSession& session, const std::vector<uint8_t>& dff,
                      ClothesModel& model, std::string& error);

bool ReadClothesSkeleton(const SourceModel& model, ClothesSkeleton& skeleton, std::string& error);


// Node index of each node's parent, -1 for the root.
std::vector<int> NodeParents(const SourceModel& model, const ClothesSkeleton& skeleton);

}
