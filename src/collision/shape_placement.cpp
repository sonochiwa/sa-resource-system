#include "collision/shape_placement.h"

#include <algorithm>
#include <cmath>

namespace collision {
namespace {

// Relative difference between axis scales, and the share of an axis off the
// model axis it follows, that float noise explains.
constexpr float kTolerance = 0.001f;

float At(const model::Mat4& a, int row, int column) {
    return a.m[column * 4 + row];
}

}  // namespace

bool PlaceSphere(const model::Mat4& world, float radius, model::Vec3& centre, float& placed) {
    const model::Vec3 lengths = model::AxisLengths(world);
    const float largest = std::max({lengths.x, lengths.y, lengths.z});
    const float smallest = std::min({lengths.x, lengths.y, lengths.z});
    centre = {world.m[12], world.m[13], world.m[14]};
    placed = radius * largest;
    return largest - smallest <= kTolerance * largest;
}

bool PlaceBox(const model::Mat4& world, const model::Vec3& size, model::Vec3& min,
              model::Vec3& max) {
    const float half[3] = {size.x * 0.5f, size.y * 0.5f, size.z * 0.5f};
    const model::Vec3 axes = model::AxisLengths(world);
    const float lengths[3] = {axes.x, axes.y, axes.z};
    float extent[3] = {};
    bool aligned = true;
    for (int column = 0; column < 3; ++column) {
        const float length = lengths[column];
        int along = 0;
        // The sign of a size stays, so a vanilla box stored inside out (min
        // above max) is written back the same; a mirroring node does not
        // turn a box inside out.
        for (int row = 0; row < 3; ++row) {
            const float value = std::fabs(At(world, row, column));
            extent[row] += value * half[column];
            along += value > kTolerance * length ? 1 : 0;
        }
        aligned = aligned && along <= 1;
    }
    const float centre[3] = {world.m[12], world.m[13], world.m[14]};
    min = {centre[0] - extent[0], centre[1] - extent[1], centre[2] - extent[2]};
    max = {centre[0] + extent[0], centre[1] + extent[1], centre[2] + extent[2]};
    return aligned;
}

}  // namespace collision
