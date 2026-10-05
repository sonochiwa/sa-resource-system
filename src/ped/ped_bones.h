#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// The stock ped skeleton (format.md 6.1).
namespace ped {

struct StockBone {
    int32_t boneId;
    // The vanilla frame name the loader writes, leading spaces included.
    const char* name;
    // Bone ID of the parent bone, -1 for the clump root.
    int32_t parentBoneId;
};

constexpr size_t kStockBoneCount = 32;

// The bones in male01's HAnim order, which static animation groups are bound
// to and the jetpack and swim code index by position.
extern const std::array<StockBone, kStockBoneCount> kStockBones;

// Index of the bone in kStockBones, or -1.
int StockBoneIndex(int32_t boneId);

}  // namespace ped
