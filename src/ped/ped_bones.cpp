#include "ped/ped_bones.h"

namespace ped {

const std::array<StockBone, kStockBoneCount> kStockBones = {{
    {0, "Root", -1},
    {1, " Pelvis", 0},
    {2, " Spine", 1},
    {3, " Spine1", 2},
    {4, " Neck", 3},
    {5, " Head", 4},
    {8, "Jaw", 5},
    {6, "L Brow", 5},
    {7, "R Brow", 5},
    {31, "Bip01 L Clavicle", 4},
    {32, " L UpperArm", 31},
    {33, " L ForeArm", 32},
    {34, " L Hand", 33},
    {35, " L Finger", 34},
    {36, "L Finger01", 35},
    {21, "Bip01 R Clavicle", 4},
    {22, " R UpperArm", 21},
    {23, " R ForeArm", 22},
    {24, " R Hand", 23},
    {25, " R Finger", 24},
    {26, "R Finger01", 25},
    {302, "L breast", 3},
    {301, "R breast", 3},
    {201, "Belly", 2},
    {41, " L Thigh", 1},
    {42, " L Calf", 41},
    {43, " L Foot", 42},
    {44, " L Toe0", 43},
    {51, " R Thigh", 1},
    {52, " R Calf", 51},
    {53, " R Foot", 52},
    {54, " R Toe0", 53},
}};

const std::array<int32_t, kStockBoneCount> kStockFrameOrder = {
    0,  1,  51, 41, 2,  201, 3,  301, 302, 4,  21, 31, 5,  7,  6,  8,
    32, 33, 34, 35, 36, 22,  23, 24,  25,  26, 42, 43, 44, 52, 53, 54,
};

int StockBoneIndex(int32_t boneId) {
    for (size_t i = 0; i < kStockBones.size(); ++i) {
        if (kStockBones[i].boneId == boneId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

}  // namespace ped
