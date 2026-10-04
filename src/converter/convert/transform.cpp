#include "converter/convert/transform.h"

#include "model/transform.h"

#include <algorithm>
#include <cmath>

namespace convert {

namespace {

// Columns within this of orthogonal and unit length count as a rotation.
constexpr double kOrthogonalTolerance = 1e-5;
constexpr double kUnitScaleTolerance = 1e-6;

// The axis change moves each row and column to the other axis set (Y and Z
// swap) and negates the one marked, so every element is copied as stored,
// signed zeros included: glTF Z is -GTA Y, GTA Y is -glTF Z.
Matrix4 ChangeAxes(const Matrix4& matrix, int negated) {
    constexpr int kAxis[4] = {0, 2, 1, 3};
    Matrix4 result;
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            const double value = matrix.At(kAxis[row], kAxis[column]);
            const bool flip = row < 3 && (row == negated) != (column == negated);
            result.At(row, column) = flip ? -value : value;
        }
    }
    return result;
}

double Dot(const double* a, const double* b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

std::array<float, 4> QuaternionFromRotation(const double r[3][3]) {
    // r[row][column]; Shepperd's method picks the largest diagonal term for stability.
    const double trace = r[0][0] + r[1][1] + r[2][2];
    double q[4];
    if (trace > 0.0) {
        const double s = std::sqrt(trace + 1.0) * 2.0;
        q[3] = 0.25 * s;
        q[0] = (r[2][1] - r[1][2]) / s;
        q[1] = (r[0][2] - r[2][0]) / s;
        q[2] = (r[1][0] - r[0][1]) / s;
    } else if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
        const double s = std::sqrt(1.0 + r[0][0] - r[1][1] - r[2][2]) * 2.0;
        q[3] = (r[2][1] - r[1][2]) / s;
        q[0] = 0.25 * s;
        q[1] = (r[0][1] + r[1][0]) / s;
        q[2] = (r[0][2] + r[2][0]) / s;
    } else if (r[1][1] > r[2][2]) {
        const double s = std::sqrt(1.0 + r[1][1] - r[0][0] - r[2][2]) * 2.0;
        q[3] = (r[0][2] - r[2][0]) / s;
        q[0] = (r[0][1] + r[1][0]) / s;
        q[1] = 0.25 * s;
        q[2] = (r[1][2] + r[2][1]) / s;
    } else {
        const double s = std::sqrt(1.0 + r[2][2] - r[0][0] - r[1][1]) * 2.0;
        q[3] = (r[1][0] - r[0][1]) / s;
        q[0] = (r[0][2] + r[2][0]) / s;
        q[1] = (r[1][2] + r[2][1]) / s;
        q[2] = 0.25 * s;
    }
    const double length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    std::array<float, 4> result{};
    for (size_t i = 0; i < 4; ++i) {
        result[i] = static_cast<float>(q[i] / length);
    }
    return result;
}

}

Matrix4 FromRwFrame(const std::array<float, 12>& rightUpAtPos) {
    Matrix4 result;
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 3; ++row) {
            result.At(row, column) = rightUpAtPos[static_cast<size_t>(column * 3 + row)];
        }
    }
    return result;
}

Matrix4 Multiply(const Matrix4& a, const Matrix4& b) {
    Matrix4 result;
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k) {
                sum += a.At(row, k) * b.At(k, column);
            }
            result.At(row, column) = sum;
        }
    }
    return result;
}

Matrix4 InverseAffine(const Matrix4& matrix) {
    const double a = matrix.At(0, 0), b = matrix.At(0, 1), c = matrix.At(0, 2);
    const double d = matrix.At(1, 0), e = matrix.At(1, 1), f = matrix.At(1, 2);
    const double g = matrix.At(2, 0), h = matrix.At(2, 1), i = matrix.At(2, 2);
    const double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    Matrix4 result;
    if (std::fabs(det) < 1e-12) {
        return result;
    }
    const double inv[3][3] = {
        {(e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det},
        {(f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det},
        {(d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det}};
    for (int row = 0; row < 3; ++row) {
        double translation = 0.0;
        for (int column = 0; column < 3; ++column) {
            result.At(row, column) = inv[row][column];
            translation -= inv[row][column] * matrix.At(column, 3);
        }
        result.At(row, 3) = translation;
    }
    return result;
}

Vec3d TransformPoint(const Matrix4& matrix, const Vec3d& point) {
    Vec3d result;
    result.x = matrix.At(0, 0) * point.x + matrix.At(0, 1) * point.y + matrix.At(0, 2) * point.z +
               matrix.At(0, 3);
    result.y = matrix.At(1, 0) * point.x + matrix.At(1, 1) * point.y + matrix.At(1, 2) * point.z +
               matrix.At(1, 3);
    result.z = matrix.At(2, 0) * point.x + matrix.At(2, 1) * point.y + matrix.At(2, 2) * point.z +
               matrix.At(2, 3);
    return result;
}

double Determinant3(const Matrix4& matrix) {
    const double a = matrix.At(0, 0), b = matrix.At(0, 1), c = matrix.At(0, 2);
    const double d = matrix.At(1, 0), e = matrix.At(1, 1), f = matrix.At(1, 2);
    const double g = matrix.At(2, 0), h = matrix.At(2, 1), i = matrix.At(2, 2);
    return a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
}

Matrix4 NormalMatrix(const Matrix4& matrix) {
    const Matrix4 inverse = InverseAffine(matrix);
    Matrix4 result;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            result.At(row, column) = inverse.At(column, row);
        }
    }
    return result;
}

Vec3d TransformNormal(const Matrix4& normalMatrix, const Vec3d& normal) {
    Matrix4 linear = normalMatrix;
    linear.At(0, 3) = linear.At(1, 3) = linear.At(2, 3) = 0.0;
    const Vec3d moved = TransformPoint(linear, normal);
    const double length = std::sqrt(moved.x * moved.x + moved.y * moved.y + moved.z * moved.z);
    if (length <= 1e-12) {
        return {0.0, 0.0, 1.0};
    }
    return {moved.x / length, moved.y / length, moved.z / length};
}

Matrix4 GtaToGltf(const Matrix4& matrix) {
    return ChangeAxes(matrix, 2);
}

Matrix4 GltfToGta(const Matrix4& matrix) {
    return ChangeAxes(matrix, 1);
}

std::array<float, 3> GtaToGltf(float x, float y, float z) {
    return {x, z, -y};
}

std::array<float, 3> GltfToGta(float x, float y, float z) {
    return {x, -z, y};
}

namespace {

// Translation, rotation and scale when the matrix has that form, else the
// matrix: animation targets take translation, rotation and scale only.
void SetTrsTransform(const Matrix4& gltfMatrix, gltf::Node& node) {
    double axes[3][3];
    double scale[3];
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            axes[column][row] = gltfMatrix.At(row, column);
        }
        scale[column] = std::sqrt(Dot(axes[column], axes[column]));
    }
    const double det = axes[0][0] * (axes[1][1] * axes[2][2] - axes[1][2] * axes[2][1]) -
                       axes[1][0] * (axes[0][1] * axes[2][2] - axes[0][2] * axes[2][1]) +
                       axes[2][0] * (axes[0][1] * axes[1][2] - axes[0][2] * axes[1][1]);
    const auto perpendicular = [&](int a, int b) {
        return std::fabs(Dot(axes[a], axes[b])) < kOrthogonalTolerance * scale[a] * scale[b];
    };
    const bool orthogonal = perpendicular(0, 1) && perpendicular(0, 2) && perpendicular(1, 2);
    if (!orthogonal || det <= 0.0 || scale[0] == 0.0 || scale[1] == 0.0 || scale[2] == 0.0) {
        node.hasMatrix = true;
        for (size_t i = 0; i < 16; ++i) {
            node.matrix[i] = static_cast<float>(gltfMatrix.m[i]);
        }
        return;
    }
    double rotation[3][3];
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            rotation[row][column] = axes[column][row] / scale[column];
        }
        const bool unit = std::fabs(scale[column] - 1.0) < kUnitScaleTolerance;
        node.scale[static_cast<size_t>(column)] = unit ? 1.0f : static_cast<float>(scale[column]);
        node.translation[static_cast<size_t>(column)] =
            static_cast<float>(gltfMatrix.At(column, 3));
    }
    node.rotation = QuaternionFromRotation(rotation);
    const bool identityRotation = std::fabs(node.rotation[0]) < 1e-8f &&
                                  std::fabs(node.rotation[1]) < 1e-8f &&
                                  std::fabs(node.rotation[2]) < 1e-8f;
    if (identityRotation) {
        node.rotation = {0.0f, 0.0f, 0.0f, 1.0f};
    }
}

}

void SetNodeTransform(const Matrix4& gltfMatrix, gltf::Node& node) {
    node.hasMatrix = true;
    for (size_t i = 0; i < 16; ++i) {
        node.matrix[i] = static_cast<float>(gltfMatrix.m[i]);
    }
}

Matrix4 NodeMatrix(const gltf::Node& node) {
    Matrix4 result;
    if (node.hasMatrix) {
        for (size_t i = 0; i < 16; ++i) {
            result.m[i] = node.matrix[i];
        }
        return result;
    }
    const double x = node.rotation[0], y = node.rotation[1], z = node.rotation[2];
    const double w = node.rotation[3];
    const double rotation[3][3] = {
        {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
        {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
        {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)},
    };
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            const double scale = node.scale[static_cast<size_t>(column)];
            result.At(row, column) = rotation[row][column] * scale;
        }
        result.At(row, 3) = node.translation[static_cast<size_t>(row)];
    }
    return result;
}

bool IsIdentity(const Matrix4& matrix, double tolerance) {
    return MaxDifference(matrix, Matrix4{}) <= tolerance;
}

double MaxDifference(const Matrix4& a, const Matrix4& b) {
    double result = 0.0;
    for (size_t i = 0; i < 16; ++i) {
        result = std::max(result, std::fabs(a.m[i] - b.m[i]));
    }
    return result;
}

Matrix4 RigidPart(const Matrix4& matrix) {
    double axes[3][3];
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            axes[column][row] = matrix.At(row, column);
        }
    }
    const auto normalize = [](double* v, const double* fallback) {
        const double length = std::sqrt(Dot(v, v));
        for (int i = 0; i < 3; ++i) {
            v[i] = length > 1e-12 ? v[i] / length : fallback[i];
        }
    };
    const double unitX[3] = {1.0, 0.0, 0.0};
    const double unitY[3] = {0.0, 1.0, 0.0};
    normalize(axes[0], unitX);
    const double along = Dot(axes[0], axes[1]);
    for (int i = 0; i < 3; ++i) {
        axes[1][i] -= axes[0][i] * along;
    }
    normalize(axes[1], unitY);
    axes[2][0] = axes[0][1] * axes[1][2] - axes[0][2] * axes[1][1];
    axes[2][1] = axes[0][2] * axes[1][0] - axes[0][0] * axes[1][2];
    axes[2][2] = axes[0][0] * axes[1][1] - axes[0][1] * axes[1][0];
    Matrix4 result = matrix;
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row) {
            result.At(row, column) = axes[column][row];
        }
    }
    for (int column = 0; column < 3; ++column) {
        result.At(3, column) = 0.0;
    }
    result.At(3, 3) = 1.0;
    return result;
}

Matrix4 RebuiltFrame(const Matrix4& matrix) {
    model::Mat4 loader = {};
    for (size_t i = 0; i < 16; ++i) {
        loader.m[i] = static_cast<float>(matrix.m[i]);
    }
    return model::IsRigid(loader) ? matrix : RigidPart(matrix);
}

bool SetJointTransform(const Matrix4& gtaLocal, gltf::Node& node) {
    SetTrsTransform(GtaToGltf(gtaLocal), node);
    if (!node.hasMatrix) {
        return true;
    }
    node.hasMatrix = false;
    SetTrsTransform(RigidPart(GtaToGltf(gtaLocal)), node);
    return false;
}

bool SetModelJointTransform(const Matrix4& gtaLocal, gltf::Node& node) {
    gltf::Node trs;
    const bool kept = SetJointTransform(gtaLocal, trs);
    SetNodeTransform(GtaToGltf(kept ? gtaLocal : RigidPart(gtaLocal)), node);
    return kept;
}

}
