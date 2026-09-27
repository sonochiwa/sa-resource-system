#include "model/tangents.h"

#include <cmath>

namespace model {
namespace {

// Triangles whose UV area is below this carry no texture direction.
constexpr float kMinUvArea = 1e-12f;
constexpr float kMinLength = 1e-8f;

Vec3 Sub(const Vec3& a, const Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 Add(const Vec3& a, const Vec3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec3 Scale(const Vec3& a, float s) {
    return {a.x * s, a.y * s, a.z * s};
}

float Dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float Length(const Vec3& a) {
    return std::sqrt(Dot(a, a));
}

// The angle at corner a of triangle a, b, c.
float CornerAngle(const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 ab = Sub(b, a);
    const Vec3 ac = Sub(c, a);
    const float lengths = Length(ab) * Length(ac);
    if (lengths < kMinLength) {
        return 0.0f;
    }
    const float cosine = Dot(ab, ac) / lengths;
    return std::acos(cosine < -1.0f ? -1.0f : (cosine > 1.0f ? 1.0f : cosine));
}

// Any unit vector perpendicular to the normal, for vertices whose triangles
// have no usable texture direction.
Vec3 Perpendicular(const Vec3& normal) {
    const Vec3 axis = std::fabs(normal.x) < 0.9f ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f};
    const Vec3 tangent = Sub(axis, Scale(normal, Dot(normal, axis)));
    return Scale(tangent, 1.0f / Length(tangent));
}

bool Complete(const MeshData& mesh) {
    if (mesh.tangents.size() != mesh.positions.size()) {
        return false;
    }
    for (const Tangent& tangent : mesh.tangents) {
        if (tangent.w == 0.0f) {
            return false;
        }
    }
    return true;
}

struct Frame {
    Vec3 tangent;
    Vec3 bitangent;
};

// Texture-space directions of one triangle: dP/dU and dP/d(-V).
bool TriangleFrame(const MeshData& mesh, const std::vector<float>& uvs, const uint32_t (&v)[3],
                   Frame& frame) {
    const Vec3 e1 = Sub(mesh.positions[v[1]], mesh.positions[v[0]]);
    const Vec3 e2 = Sub(mesh.positions[v[2]], mesh.positions[v[0]]);
    const float du1 = uvs[v[1] * 2] - uvs[v[0] * 2];
    const float du2 = uvs[v[2] * 2] - uvs[v[0] * 2];
    const float dv1 = uvs[v[0] * 2 + 1] - uvs[v[1] * 2 + 1];
    const float dv2 = uvs[v[0] * 2 + 1] - uvs[v[2] * 2 + 1];
    const float determinant = du1 * dv2 - du2 * dv1;
    if (std::fabs(determinant) < kMinUvArea) {
        return false;
    }
    const float r = 1.0f / determinant;
    frame.tangent = Scale(Sub(Scale(e1, dv2), Scale(e2, dv1)), r);
    frame.bitangent = Scale(Sub(Scale(e2, du1), Scale(e1, du2)), r);
    return true;
}

}  // namespace

std::vector<Tangent> MeshTangents(const MeshData& mesh, int uvSet) {
    if (Complete(mesh)) {
        return mesh.tangents;
    }
    const std::vector<float>& uvs = uvSet == 1 ? mesh.uv1 : mesh.uv0;
    const size_t count = mesh.positions.size();
    if (mesh.normals.size() != count || uvs.size() != count * 2) {
        return {};
    }
    std::vector<Frame> sums(count, Frame{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}});
    for (const Triangle& triangle : mesh.triangles) {
        const uint32_t(&v)[3] = triangle.vertices;
        Frame frame = {};
        if (!TriangleFrame(mesh, uvs, v, frame)) {
            continue;
        }
        for (int corner = 0; corner < 3; ++corner) {
            const float weight = CornerAngle(mesh.positions[v[corner]],
                                             mesh.positions[v[(corner + 1) % 3]],
                                             mesh.positions[v[(corner + 2) % 3]]);
            Frame& sum = sums[v[corner]];
            sum.tangent = Add(sum.tangent, Scale(frame.tangent, weight));
            sum.bitangent = Add(sum.bitangent, Scale(frame.bitangent, weight));
        }
    }
    std::vector<Tangent> tangents(count);
    for (size_t i = 0; i < count; ++i) {
        const Vec3& normal = mesh.normals[i];
        Vec3 tangent = Sub(sums[i].tangent, Scale(normal, Dot(normal, sums[i].tangent)));
        const float length = Length(tangent);
        tangent = length > kMinLength ? Scale(tangent, 1.0f / length) : Perpendicular(normal);
        const float handedness = Dot(Cross(normal, tangent), sums[i].bitangent) < 0.0f ? -1.0f
                                                                                       : 1.0f;
        tangents[i] = {tangent.x, tangent.y, tangent.z, handedness};
    }
    return tangents;
}

}  // namespace model
