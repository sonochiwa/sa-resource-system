#pragma once

#include <cstdint>

namespace model {

struct Vec3 {
    float x, y, z;
};

// Affine 4x4 transform, column-major as glTF stores it.
struct Mat4 {
    float m[16];
};

Mat4 Identity();
Mat4 Multiply(const Mat4& a, const Mat4& b);
Mat4 InverseAffine(const Mat4& a);

// glTF is Y-up, GTA is Z-up: GTA (x, y, z) = glTF (x, -z, y).
Mat4 GltfToGta(const Mat4& gltf);
Vec3 GltfToGta(const Vec3& gltf);

Vec3 TransformPoint(const Mat4& a, const Vec3& point);
// Transforms a normal with the inverse transpose and renormalizes it.
Vec3 TransformNormal(const Mat4& normalMatrix, const Vec3& normal);
Mat4 NormalMatrix(const Mat4& a);
float Determinant3(const Mat4& a);

// Rotation and translation of a transform with scale, shear and mirroring
// removed. Frames the engine rebuilds from a rotation get this part; the rest
// is baked into their geometry (format.md 5.2).
Mat4 RigidPart(const Mat4& a);

// True when the transform is a rotation and a translation only: unit axes at
// right angles, not mirrored, within float noise.
bool IsRigid(const Mat4& a);

// Length of each axis: the scale along it.
Vec3 AxisLengths(const Mat4& a);

// The matrix type flags RenderWare gives a frame matrix it reads from a DFF:
// the frame list reader runs RwMatrixOptimize with its default tolerance and
// clears the identity flag, so a matrix is normal when its axes have unit
// length and orthogonal when they stand at right angles.
uint32_t StreamMatrixFlags(const Mat4& a);

// True when the transforms agree within 1 mm and about 0.01 degrees.
bool NearlyEqual(const Mat4& a, const Mat4& b);

// The bake of a mesh node into its frame: inverse(frameWorld) x world, and
// exactly identity when the frame has the node's own transform, so the
// vertices of a mesh on its own frame stay as stored.
Mat4 BakeInto(const Mat4& frameWorld, const Mat4& world);

}  // namespace model
