#pragma once

#include <array>
#include <cstdint>

namespace convert {

struct StockBone {
    int32_t boneId;
    // The frame name male01.dff stores, leading spaces included.
    const char* name;
    // Bone ID of the parent bone, -1 for the clump root.
    int32_t parentBoneId;
};

constexpr size_t kStockBoneCount = 32;

// The stock ped skeleton in male01's HAnim order (format.md 8.1), the order
// the engine binds static animation groups to.
extern const std::array<StockBone, kStockBoneCount> kStockBones;

// Index of the bone in kStockBones, or -1.
int StockBoneIndex(int32_t boneId);

}
