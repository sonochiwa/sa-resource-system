#include "model/transform.h"

#include "game/rw_types.h"

#include <cmath>

namespace model {
namespace {

constexpr float kPositionTolerance = 0.001f;
// Direction cosine difference of about 0.01 degrees.
constexpr float kAxisTolerance = 0.000175f;
// Axis length and direction cosine noise that float frames carry; a scale
// of 0.1 % or more is authored.
constexpr float kRigidTolerance = 0.001f;

float& At(Mat4& a, int row, int column) {
    return a.m[column * 4 + row];
}

float At(const Mat4& a, int row, int column) {
    return a.m[column * 4 + row];
}

Vec3 Column(const Mat4& a, int column) {
    return {At(a, 0, column), At(a, 1, column), At(a, 2, column)};
}

void SetColumn(Mat4& a, int column, const Vec3& value) {
    At(a, 0, column) = value.x;
    At(a, 1, column) = value.y;
    At(a, 2, column) = value.z;
}

float Dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

Vec3 Scaled(const Vec3& a, float s) {
    return {a.x * s, a.y * s, a.z * s};
}

Vec3 Minus(const Vec3& a, const Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 Normalized(const Vec3& a, const Vec3& fallback) {
    const float length = std::sqrt(Dot(a, a));
    return length > 1e-12f ? Scaled(a, 1.0f / length) : fallback;
}

}  // namespace

Mat4 Identity() {
    Mat4 a = {};
    a.m[0] = a.m[5] = a.m[10] = a.m[15] = 1.0f;
    return a;
}

Mat4 Multiply(const Mat4& a, const Mat4& b) {
    Mat4 result = {};
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += At(a, row, k) * At(b, k, column);
            }
            At(result, row, column) = sum;
        }
    }
    return result;
}

Mat4 InverseAffine(const Mat4& a) {
    const Vec3 c0 = Column(a, 0);
    const Vec3 c1 = Column(a, 1);
    const Vec3 c2 = Column(a, 2);
    const float determinant = Dot(c0, Cross(c1, c2));
    const float inverse = std::fabs(determinant) > 1e-20f ? 1.0f / determinant : 0.0f;

    // Rows of the inverse 3x3 are the cross products of the columns.
    const Vec3 r0 = Scaled(Cross(c1, c2), inverse);
    const Vec3 r1 = Scaled(Cross(c2, c0), inverse);
    const Vec3 r2 = Scaled(Cross(c0, c1), inverse);
    const Vec3 t = Column(a, 3);

    Mat4 result = Identity();
    const Vec3 rows[3] = {r0, r1, r2};
    for (int row = 0; row < 3; ++row) {
        At(result, row, 0) = rows[row].x;
        At(result, row, 1) = rows[row].y;
        At(result, row, 2) = rows[row].z;
        At(result, row, 3) = -Dot(rows[row], t);
    }
    return result;
}

// Each row and column moves to its GTA axis and changes sign with it, so
// every element is copied as stored, signed zeros included.
Mat4 GltfToGta(const Mat4& gltf) {
    constexpr int kAxis[4] = {0, 2, 1, 3};
    constexpr bool kNegated[4] = {false, true, false, false};
    Mat4 gta = {};
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            const float value = At(gltf, kAxis[row], kAxis[column]);
            const bool flip = row < 3 && kNegated[row] != kNegated[column];
            At(gta, row, column) = flip ? -value : value;
        }
    }
    return gta;
}

Vec3 GltfToGta(const Vec3& gltf) {
    return {gltf.x, -gltf.z, gltf.y};
}

Vec3 TransformPoint(const Mat4& a, const Vec3& point) {
    return {
        At(a, 0, 0) * point.x + At(a, 0, 1) * point.y + At(a, 0, 2) * point.z + At(a, 0, 3),
        At(a, 1, 0) * point.x + At(a, 1, 1) * point.y + At(a, 1, 2) * point.z + At(a, 1, 3),
        At(a, 2, 0) * point.x + At(a, 2, 1) * point.y + At(a, 2, 2) * point.z + At(a, 2, 3),
    };
}

Vec3 TransformNormal(const Mat4& normalMatrix, const Vec3& normal) {
    const Vec3 moved = {
        At(normalMatrix, 0, 0) * normal.x + At(normalMatrix, 0, 1) * normal.y +
            At(normalMatrix, 0, 2) * normal.z,
        At(normalMatrix, 1, 0) * normal.x + At(normalMatrix, 1, 1) * normal.y +
            At(normalMatrix, 1, 2) * normal.z,
        At(normalMatrix, 2, 0) * normal.x + At(normalMatrix, 2, 1) * normal.y +
            At(normalMatrix, 2, 2) * normal.z,
    };
    return Normalized(moved, {0.0f, 0.0f, 1.0f});
}

Mat4 NormalMatrix(const Mat4& a) {
    const Mat4 inverse = InverseAffine(a);
    Mat4 result = Identity();
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            At(result, row, column) = At(inverse, column, row);
        }
    }
    return result;
}

float Determinant3(const Mat4& a) {
    return Dot(Column(a, 0), Cross(Column(a, 1), Column(a, 2)));
}

Mat4 RigidPart(const Mat4& a) {
    const Vec3 x = Normalized(Column(a, 0), {1.0f, 0.0f, 0.0f});
    const Vec3 yRaw = Column(a, 1);
    const Vec3 y = Normalized(Minus(yRaw, Scaled(x, Dot(x, yRaw))), {0.0f, 1.0f, 0.0f});
    const Vec3 z = Cross(x, y);

    Mat4 result = Identity();
    SetColumn(result, 0, x);
    SetColumn(result, 1, y);
    SetColumn(result, 2, z);
    SetColumn(result, 3, Column(a, 3));
    return result;
}

bool IsRigid(const Mat4& a) {
    const Vec3 x = Column(a, 0);
    const Vec3 y = Column(a, 1);
    const Vec3 z = Column(a, 2);
    const Vec3 lengths = AxisLengths(a);
    if (std::fabs(lengths.x - 1.0f) > kRigidTolerance ||
        std::fabs(lengths.y - 1.0f) > kRigidTolerance ||
        std::fabs(lengths.z - 1.0f) > kRigidTolerance) {
        return false;
    }
    return std::fabs(Dot(x, y)) <= kRigidTolerance && std::fabs(Dot(x, z)) <= kRigidTolerance &&
           std::fabs(Dot(y, z)) <= kRigidTolerance && Determinant3(a) > 0.0f;
}

Vec3 AxisLengths(const Mat4& a) {
    const Vec3 x = Column(a, 0);
    const Vec3 y = Column(a, 1);
    const Vec3 z = Column(a, 2);
    return {std::sqrt(Dot(x, x)), std::sqrt(Dot(y, y)), std::sqrt(Dot(z, z))};
}

uint32_t StreamMatrixFlags(const Mat4& a) {
    const Vec3 x = Column(a, 0);
    const Vec3 y = Column(a, 1);
    const Vec3 z = Column(a, 2);
    const float xn = Dot(x, x) - 1.0f;
    const float yn = Dot(y, y) - 1.0f;
    const float zn = Dot(z, z) - 1.0f;
    const float normalError = xn * xn + yn * yn + zn * zn;
    const float xy = Dot(x, y);
    const float xz = Dot(x, z);
    const float yz = Dot(y, z);
    const float orthogonalError = xy * xy + xz * xz + yz * yz;
    uint32_t flags = 0;
    flags |= normalError <= game::kMatrixOptimizeTolerance ? game::kMatrixTypeNormal : 0;
    flags |= orthogonalError <= game::kMatrixOptimizeTolerance ? game::kMatrixTypeOrthogonal : 0;
    return flags;
}

Mat4 BakeInto(const Mat4& frameWorld, const Mat4& world) {
    bool same = true;
    for (int i = 0; i < 16; ++i) {
        same = same && frameWorld.m[i] == world.m[i];
    }
    return same ? Identity() : Multiply(InverseAffine(frameWorld), world);
}

bool NearlyEqual(const Mat4& a, const Mat4& b) {
    for (int column = 0; column < 4; ++column) {
        const float tolerance = column == 3 ? kPositionTolerance : kAxisTolerance;
        for (int row = 0; row < 3; ++row) {
            if (std::fabs(At(a, row, column) - At(b, row, column)) > tolerance) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace model
