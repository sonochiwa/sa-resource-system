#include "ped_tests.h"

#include "ped/ped_bones.h"
#include "ped/ped_skeleton.h"
#include "ped/skin_stream.h"
#include "test_support.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace tests {
namespace {

using Parents = std::array<int, ped::kStockBoneCount>;

Parents StockParents() {
    Parents parents{};
    for (size_t bone = 0; bone < ped::kStockBoneCount; ++bone) {
        parents[bone] = ped::StockBoneIndex(ped::kStockBones[bone].parentBoneId);
    }
    return parents;
}

// Parent bone ID of every node as the engine's matrix stack walk gives it
// (RpHAnimHierarchyUpdateMatrices), -1 below the clump root.
std::vector<int32_t> WalkedParents(const std::vector<ped::HAnimNode>& nodes, bool& balanced) {
    std::vector<int32_t> result;
    std::vector<int32_t> stack = {-1};
    int32_t parent = -1;
    balanced = true;
    for (size_t i = 0; i < nodes.size(); ++i) {
        result.push_back(parent);
        if (nodes[i].flags & ped::kHAnimPush) {
            stack.push_back(parent);
        }
        parent = nodes[i].boneId;
        if (nodes[i].flags & ped::kHAnimPop) {
            balanced = balanced && !stack.empty() && (stack.size() > 1 || i + 1 == nodes.size());
            parent = stack.empty() ? -1 : stack.back();
            if (!stack.empty()) {
                stack.pop_back();
            }
        }
    }
    balanced = balanced && stack.empty();
    return result;
}

// True when walking the nodes gives every bone the parent of the tree.
bool WalkMatches(const std::vector<ped::HAnimNode>& nodes, const Parents& parents) {
    bool balanced = false;
    const std::vector<int32_t> walked = WalkedParents(nodes, balanced);
    for (size_t i = 0; i < nodes.size(); ++i) {
        const int bone = ped::StockBoneIndex(nodes[i].boneId);
        const int parent = parents[static_cast<size_t>(bone)];
        const int32_t parentId =
            parent < 0 ? -1 : ped::kStockBones[static_cast<size_t>(parent)].boneId;
        if (walked[i] != parentId) {
            return false;
        }
    }
    return balanced && nodes.size() == ped::kStockBoneCount;
}

void TestStockTree() {
    std::vector<ped::HAnimNode> nodes;
    std::string error;
    const Parents parents = StockParents();
    Check(ped::HierarchyOfTree(parents, nodes, error), "stock tree: " + error);
    bool stockOrder = nodes.size() == ped::kStockBoneCount;
    for (size_t i = 0; stockOrder && i < nodes.size(); ++i) {
        stockOrder = nodes[i].boneId == ped::kStockBones[i].boneId;
    }
    Check(stockOrder, "the stock tree keeps the stock order");
    Check(WalkMatches(nodes, parents), "the stock flags walk the stock tree");
    Check(nodes.size() == ped::kStockBoneCount && nodes[0].flags == 0 &&
              nodes[6].flags == (ped::kHAnimPush | ped::kHAnimPop) &&
              nodes[31].flags == ped::kHAnimPop,
          "Root, Jaw and R Toe0 carry male01's flags");
}

// Vanilla hern: bone 3 below the pelvis and bone 2 below it, holding the neck,
// the breasts and the belly's sibling; its DFF lists the nodes 0, 1, 3, 2.
void TestSwappedSpine() {
    Parents parents = StockParents();
    const auto at = [](int32_t boneId) {
        return static_cast<size_t>(ped::StockBoneIndex(boneId));
    };
    parents[at(3)] = ped::StockBoneIndex(1);
    parents[at(2)] = ped::StockBoneIndex(3);
    parents[at(201)] = ped::StockBoneIndex(3);
    parents[at(4)] = ped::StockBoneIndex(2);
    parents[at(301)] = ped::StockBoneIndex(2);
    parents[at(302)] = ped::StockBoneIndex(2);
    std::vector<ped::HAnimNode> nodes;
    std::string error;
    Check(ped::HierarchyOfTree(parents, nodes, error), "swapped spine: " + error);
    Check(nodes.size() == ped::kStockBoneCount && nodes[2].boneId == 3 && nodes[3].boneId == 2 &&
              nodes[4].boneId == 4 && nodes[23].boneId == 201,
          "the swapped spine is listed in hern's order");
    Check(WalkMatches(nodes, parents), "hern's flags walk hern's tree");
}

void TestTwoTopJoints() {
    Parents parents = StockParents();
    parents[static_cast<size_t>(ped::StockBoneIndex(41))] = -1;
    std::vector<ped::HAnimNode> nodes;
    std::string error;
    Check(!ped::HierarchyOfTree(parents, nodes, error),
          "a second joint below the clump root is rejected");
}

uint32_t WordAt(const std::vector<uint8_t>& stream, size_t offset) {
    uint32_t word = 0;
    std::memcpy(&word, stream.data() + offset, sizeof(word));
    return word;
}

// format.md 6.3: the hierarchy header and the matrices' flag and pad words
// reach the plugin streams as stored.
void TestStoredWords() {
    const std::vector<uint8_t> hanim = ped::HAnimStream(1, {{1, 3}}, {7, 40});
    Check(hanim.size() == 32 && WordAt(hanim, 12) == 7 && WordAt(hanim, 16) == 40,
          "the hierarchy flags and key frame size are written as given");
    model::MeshData mesh;
    mesh.positions = {{0, 0, 0}};
    mesh.joints = {{0, 0, 0, 0}};
    mesh.weights = {{1, 0, 0, 0}};
    std::vector<uint8_t> skin;
    std::string error;
    const ped::MatrixWords words = {3, 0x6E0072, 0x5C5C0000, 0xFFFFFFFF};
    const std::vector<model::Mat4> matrices = {model::Identity()};
    const bool written = ped::SkinStream(mesh, {0}, matrices, std::vector<ped::MatrixWords>{words},
                                         skin, error);
    // Header 4, one used bone, 4 indices and 16 bytes of weights, then the
    // matrix: right, flags, up, pad1, at, pad2, pos, pad3.
    const size_t matrix = 4 + 1 + 4 + 16;
    Check(written && WordAt(skin, matrix + 12) == words[0] &&
              WordAt(skin, matrix + 28) == words[1] && WordAt(skin, matrix + 44) == words[2] &&
              WordAt(skin, matrix + 60) == words[3],
          "the inverse bind matrix keeps its flag and pad words: " + error);
}

// format.md 6.3: the engine's key frames are 36 bytes, a hierarchy needs its
// own matrices, and RwMatrix flags hold only the bits RW defines.
void TestEngineValues() {
    std::string error;
    Check(ped::CheckHAnimHeader({}, error) && ped::CheckHAnimHeader({0x7000, 36}, error),
          "a header with the 36-byte key frames and RW's matrix flags is taken: " + error);
    Check(!ped::CheckHAnimHeader({0, 32}, error) && !ped::CheckHAnimHeader({0, 40}, error),
          "a key frame size other than 36 is refused");
    Check(!ped::CheckHAnimHeader({0x2, 36}, error) && !ped::CheckHAnimHeader({0x1, 36}, error) &&
              !ped::CheckHAnimHeader({0x80000000, 36}, error),
          "no matrices, a sub-hierarchy and undefined hierarchy flags are refused");
    model::MeshData mesh;
    mesh.positions = {{0, 0, 0}};
    mesh.joints = {{0, 0, 0, 0}};
    mesh.weights = {{1, 0, 0, 0}};
    const std::vector<model::Mat4> matrices = {model::Identity()};
    std::vector<uint8_t> skin;
    Check(ped::SkinStream(mesh, {0}, matrices, {{0x20003, 0xFFFFFFFF, 0, 0}}, skin, error),
          "an identity and orthonormal flag word is taken: " + error);
    Check(!ped::SkinStream(mesh, {0}, matrices, {{0x4, 0, 0, 0}}, skin, error),
          "a flag word with a bit RW does not define is refused");
}

// format.md 6.3: usedJoints gives the stored used-bone list through the
// joint mapping; without it the list is every weighted bone in order.
void TestUsedJoints() {
    model::MeshData mesh;
    mesh.positions = {{0, 0, 0}, {1, 0, 0}};
    mesh.joints = {{0, 1, 0, 0}, {2, 0, 0, 0}};
    mesh.weights = {{0.5f, 0.5f, 0, 0}, {1, 0, 0, 0}};
    const std::vector<model::Mat4> matrices(3, model::Identity());
    // Joint j is bone 2 - j.
    const std::vector<uint8_t> boneOfJoint = {2, 1, 0};
    std::vector<uint8_t> skin;
    std::string error;
    Check(ped::SkinStream(mesh, boneOfJoint, matrices, {}, skin, error) && skin[1] == 3 &&
              skin[4] == 0 && skin[5] == 1 && skin[6] == 2,
          "without usedJoints the weighted bones are listed in ascending order: " + error);
    mesh.usedJoints = {0, 2, 1};
    Check(ped::SkinStream(mesh, boneOfJoint, matrices, {}, skin, error) && skin[1] == 3 &&
              skin[4] == 2 && skin[5] == 0 && skin[6] == 1,
          "usedJoints gives the list in its order, through the joint mapping: " + error);
    mesh.weights = {{1, 0, 0, 0}, {1, 0, 0, 0}};
    mesh.usedJoints = {1, 0, 2};
    Check(ped::SkinStream(mesh, boneOfJoint, matrices, {}, skin, error) && skin[1] == 3 &&
              skin[4] == 1 && skin[2] == 1,
          "usedJoints may list a joint without weights: " + error);
    mesh.usedJoints = {0};
    Check(!ped::SkinStream(mesh, boneOfJoint, matrices, {}, skin, error),
          "usedJoints that leaves out a weighted joint is refused");
    mesh.usedJoints = {0, 2, 2};
    Check(!ped::SkinStream(mesh, boneOfJoint, matrices, {}, skin, error),
          "usedJoints that names a joint twice is refused");
    mesh.usedJoints = {0, 2, 3};
    Check(!ped::SkinStream(mesh, boneOfJoint, matrices, {}, skin, error),
          "usedJoints that names a joint outside the skin is refused");
}

void TestInvalidWeights() {
    model::MeshData mesh;
    mesh.positions = {{0, 0, 0}};
    mesh.joints = {{0, 0, 0, 0}};
    const std::vector<model::Mat4> matrices(1, model::Identity());
    std::vector<uint8_t> skin;
    std::string error;
    Check(!ped::SkinStream(mesh, {0}, matrices, {}, skin, error) &&
              error.find("one entry per vertex") != std::string::npos,
          "missing weight entries are rejected before indexing them");
    mesh.weights = {{0, 0, 0, 0}};
    Check(!ped::SkinStream(mesh, {0}, matrices, {}, skin, error) &&
              error.find("no positive bone weight") != std::string::npos,
          "an unweighted vertex is rejected");
    for (const float invalid : {-1.0f, std::numeric_limits<float>::quiet_NaN(),
                                std::numeric_limits<float>::infinity()}) {
        mesh.weights = {{1, invalid, 0, 0}};
        Check(!ped::SkinStream(mesh, {0}, matrices, {}, skin, error) &&
                  error.find("finite and non-negative") != std::string::npos,
              "negative and non-finite weights are rejected");
    }
    mesh.weights = {{0.25f, 0, 0, 0}};
    Check(ped::SkinStream(mesh, {0}, matrices, {}, skin, error),
          "positive stored weights need not be renormalised");
}

}  // namespace

void RunPedTests() {
    TestStockTree();
    TestSwappedSpine();
    TestTwoTopJoints();
    TestStoredWords();
    TestEngineValues();
    TestUsedJoints();
    TestInvalidWeights();
}

}  // namespace tests
