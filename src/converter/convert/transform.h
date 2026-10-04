#pragma once

#include "converter/gltf/gltf_document.h"

#include <array>

// Affine transforms and the axis change between GTA and glTF. GTA axes are X
// right, Y forward, Z up; glTF is Y up, so GTA (x, y, z) = glTF (x, -z, y).
namespace convert {

// Column-major 4x4 matrix, as glTF stores it.
struct Matrix4 {
    std::array<double, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    double& At(int row, int column) { return m[static_cast<size_t>(column * 4 + row)]; }
    double At(int row, int column) const { return m[static_cast<size_t>(column * 4 + row)]; }
};

struct Vec3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

// A RenderWare frame matrix: the right, up and at axes and the position.
Matrix4 FromRwFrame(const std::array<float, 12>& rightUpAtPos);
Matrix4 Multiply(const Matrix4& a, const Matrix4& b);
// Inverse of an affine matrix; singular matrices return identity.
Matrix4 InverseAffine(const Matrix4& matrix);
Vec3d TransformPoint(const Matrix4& matrix, const Vec3d& point);
double Determinant3(const Matrix4& matrix);
// The inverse transpose of the linear part, which carries normals.
Matrix4 NormalMatrix(const Matrix4& matrix);
// A normal moved by a NormalMatrix and made unit length again, as the loader
// bakes it; (0, 0, 1) when nothing is left of it.
Vec3d TransformNormal(const Matrix4& normalMatrix, const Vec3d& normal);

Matrix4 GtaToGltf(const Matrix4& matrix);
Matrix4 GltfToGta(const Matrix4& matrix);
std::array<float, 3> GtaToGltf(float x, float y, float z);
std::array<float, 3> GltfToGta(float x, float y, float z);

// Writes the matrix as the node's matrix, every element as stored, so the
// loader reads the vanilla frame matrix back bit for bit. glTF allows a
// matrix on every node no animation of the file targets, which is every node
// of a model file.
void SetNodeTransform(const Matrix4& gltfMatrix, gltf::Node& node);

// The matrix a node's translation, rotation and scale (or matrix) stand for.
Matrix4 NodeMatrix(const gltf::Node& node);

bool IsIdentity(const Matrix4& matrix, double tolerance);
double MaxDifference(const Matrix4& a, const Matrix4& b);

// Rotation and translation of a transform with scale, shear and mirroring
// removed, as the loader gives the frames the engine rebuilds (format.md
// 5.2; the rest is baked into geometry).
Matrix4 RigidPart(const Matrix4& matrix);

// A frame the engine rebuilds, as the loader gives it (model::RigidFrame):
// the matrix itself when it is a rotation within float noise, else its rigid
// part.
Matrix4 RebuiltFrame(const Matrix4& matrix);

// Sets a joint node's rest transform from a GTA-axes local matrix. Joints are
// animation targets, which glTF gives translation, rotation and scale only, so
// a matrix with shear or mirroring keeps just its rotation and translation;
// false then, for the caller's note.
bool SetJointTransform(const Matrix4& gtaLocal, gltf::Node& node);

// The same rule for a joint of a model file, which no animation of the file
// targets: written as a matrix (SetNodeTransform).
bool SetModelJointTransform(const Matrix4& gtaLocal, gltf::Node& node);

}
