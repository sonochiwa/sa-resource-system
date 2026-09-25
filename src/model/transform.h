#pragma once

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
// removed. Frames get this part; the rest is baked into their geometry.
Mat4 RigidPart(const Mat4& a);

// True when the transforms agree within 1 mm and about 0.01 degrees.
bool NearlyEqual(const Mat4& a, const Mat4& b);

}  // namespace model
