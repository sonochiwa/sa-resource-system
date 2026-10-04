#include "collision/face_groups.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <utility>

namespace collision {
namespace {

constexpr size_t kGroupedAbove = 80;
constexpr size_t kGroupSize = 50;
constexpr float kVertexScale = 128.0f;

// Three times a face centre in vertex steps, horizontally, kept in integers
// so the cut does not depend on float rounding.
struct Centre {
    int64_t x = 0;
    int64_t y = 0;
};

struct Area {
    int64_t minX = std::numeric_limits<int64_t>::max();
    int64_t minY = std::numeric_limits<int64_t>::max();
    int64_t maxX = std::numeric_limits<int64_t>::min();
    int64_t maxY = std::numeric_limits<int64_t>::min();

    void Add(const Centre& c) {
        minX = std::min(minX, c.x);
        minY = std::min(minY, c.y);
        maxX = std::max(maxX, c.x);
        maxY = std::max(maxY, c.y);
    }
    int64_t Value() const { return (maxX - minX) * (maxY - minY); }
};

// The last face of the left side of the cheapest cut of [first, last]; of
// equal cuts the one nearest the middle, then the earlier one.
size_t Cut(const std::vector<Centre>& centres, size_t first, size_t last) {
    const size_t count = last - first + 1;
    std::vector<int64_t> left(count);
    Area area;
    for (size_t i = 0; i < count; ++i) {
        area.Add(centres[first + i]);
        left[i] = area.Value();
    }
    area = Area();
    int64_t best = std::numeric_limits<int64_t>::max();
    size_t bestCut = first;
    int64_t bestDistance = std::numeric_limits<int64_t>::max();
    for (size_t i = count - 1; i > 0; --i) {
        area.Add(centres[first + i]);
        const int64_t leftCount = static_cast<int64_t>(i);
        const int64_t rightCount = static_cast<int64_t>(count - i);
        const int64_t cost = left[i - 1] * leftCount + area.Value() * rightCount;
        const int64_t distance = std::llabs(leftCount - rightCount);
        if (cost < best || (cost == best && distance <= bestDistance)) {
            best = cost;
            bestCut = first + i - 1;
            bestDistance = distance;
        }
    }
    return bestCut;
}

FaceGroup Group(const FaceMesh& mesh, size_t first, size_t last) {
    FaceGroup group;
    group.first = static_cast<uint16_t>(first);
    group.last = static_cast<uint16_t>(last);
    group.min = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                 std::numeric_limits<float>::max()};
    group.max = {std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
                 std::numeric_limits<float>::lowest()};
    for (size_t i = first; i <= last; ++i) {
        for (const uint16_t corner : mesh.faces[i].corners) {
            for (size_t axis = 0; axis < 3; ++axis) {
                const float value = mesh.vertices[corner][axis] / kVertexScale;
                group.min[axis] = std::min(group.min[axis], value);
                group.max[axis] = std::max(group.max[axis], value);
            }
        }
    }
    return group;
}

}  // namespace

std::vector<FaceGroup> GroupFaces(const FaceMesh& mesh) {
    std::vector<FaceGroup> groups;
    if (mesh.faces.size() <= kGroupedAbove) {
        return groups;
    }
    std::vector<Centre> centres;
    centres.reserve(mesh.faces.size());
    for (const Face& face : mesh.faces) {
        Centre centre;
        for (const uint16_t corner : face.corners) {
            centre.x += mesh.vertices[corner][0];
            centre.y += mesh.vertices[corner][1];
        }
        centres.push_back(centre);
    }
    // Ranges still to split, the leftmost on top, so groups come out in face
    // order.
    std::vector<std::pair<size_t, size_t>> pending = {{0, mesh.faces.size() - 1}};
    while (!pending.empty()) {
        const auto [first, last] = pending.back();
        pending.pop_back();
        if (last - first + 1 <= kGroupSize) {
            groups.push_back(Group(mesh, first, last));
            continue;
        }
        const size_t cut = Cut(centres, first, last);
        pending.push_back({cut + 1, last});
        pending.push_back({first, cut});
    }
    return groups;
}

}  // namespace collision
