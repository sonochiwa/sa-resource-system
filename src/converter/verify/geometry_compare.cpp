#include "converter/verify/state_compare.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

namespace verify {

namespace {

// Converted positions are exact. Blender stores a custom normal within about
// 0.8 degrees of its own computed normal as that normal, and texture
// coordinates pick up float noise from its V flip.
constexpr float kPositionTolerance = 1e-5f;
constexpr float kNormalTolerance = 2e-2f;
constexpr float kTexCoordTolerance = 1e-4f;
constexpr float kWeightTolerance = 1e-4f;

float WeightOf(const VertexState& vertex, uint8_t bone) {
    for (size_t i = 0; i < 4; ++i) {
        if (vertex.weights[i] != 0.0f && vertex.bones[i] == bone) {
            return vertex.weights[i];
        }
    }
    return 0.0f;
}

// Every bone's weight within the tolerance, a missing influence counting as
// weight 0: Blender drops influences below about 1e-4 and renormalises.
bool SkinClose(const VertexState& a, const VertexState& b) {
    for (const VertexState* vertex : {&a, &b}) {
        for (size_t i = 0; i < 4; ++i) {
            const uint8_t bone = vertex->bones[i];
            if (std::fabs(WeightOf(a, bone) - WeightOf(b, bone)) > kWeightTolerance) {
                return false;
            }
        }
    }
    return true;
}

bool Close(const VertexState& a, const VertexState& b) {
    for (size_t i = 0; i < 3; ++i) {
        if (std::fabs(a.position[i] - b.position[i]) > kPositionTolerance ||
            std::fabs(a.normal[i] - b.normal[i]) > kNormalTolerance) {
            return false;
        }
    }
    for (size_t set = 0; set < a.texCoords.size(); ++set) {
        for (size_t i = 0; i < 2; ++i) {
            if (std::fabs(a.texCoords[set][i] - b.texCoords[set][i]) > kTexCoordTolerance) {
                return false;
            }
        }
    }
    return a.prelight == b.prelight && a.night == b.night && SkinClose(a, b);
}

std::string PositionKey(const std::array<float, 3>& position) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.4f,%.4f,%.4f", static_cast<double>(position[0]),
                  static_cast<double>(position[1]), static_cast<double>(position[2]));
    return text;
}

// Vertices that triangles use, counted exactly and with the comparison
// tolerance (copies that differ only by float drift count once).
struct VertexCounts {
    size_t exact = 0;
    size_t tolerant = 0;
};

VertexCounts CountVertices(const GeometryState& geometry) {
    std::set<uint32_t> used;
    for (const std::array<uint32_t, 3>& triangle : geometry.triangles) {
        used.insert(triangle.begin(), triangle.end());
    }
    std::set<std::string> exact;
    std::map<std::string, std::vector<const VertexState*>> byPosition;
    VertexCounts counts;
    for (uint32_t index : used) {
        const VertexState& vertex = geometry.vertices[index];
        if (!exact.insert(std::string(reinterpret_cast<const char*>(&vertex), sizeof(vertex)))
                 .second) {
            continue;
        }
        ++counts.exact;
        std::vector<const VertexState*>& near = byPosition[PositionKey(vertex.position)];
        const bool merged = std::any_of(near.begin(), near.end(), [&](const VertexState* other) {
            return Close(*other, vertex);
        });
        near.push_back(&vertex);
        counts.tolerant += merged ? 0 : 1;
    }
    return counts;
}

struct TriangleRecord {
    std::array<const VertexState*, 3> corners{};
    std::string material;
    std::string bucket;
    bool matched = false;
};

bool Before(const std::array<float, 3>& a, const std::array<float, 3>& b) {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end());
}

// Triangles with their corners rotated to start at the smallest position, so
// the winding is kept, bucketed by material and corner positions. Triangles
// with two corners at one position are counted as degenerate and skipped.
std::vector<TriangleRecord> Triangles(const GeometryState& geometry, size_t& degenerate) {
    std::vector<TriangleRecord> records;
    for (size_t t = 0; t < geometry.triangles.size(); ++t) {
        TriangleRecord record;
        for (size_t c = 0; c < 3; ++c) {
            record.corners[c] = &geometry.vertices[geometry.triangles[t][c]];
        }
        const auto& p = record.corners;
        if (p[0]->position == p[1]->position || p[1]->position == p[2]->position ||
            p[0]->position == p[2]->position) {
            ++degenerate;
            continue;
        }
        size_t first = 0;
        for (size_t c = 1; c < 3; ++c) {
            first = Before(p[c]->position, p[first]->position) ? c : first;
        }
        std::rotate(record.corners.begin(),
                    record.corners.begin() + static_cast<ptrdiff_t>(first), record.corners.end());
        record.material =
            MaterialKey(geometry.materials[static_cast<size_t>(geometry.triangleMaterials[t])]);
        record.bucket = record.material;
        for (const VertexState* corner : record.corners) {
            record.bucket += "|" + PositionKey(corner->position);
        }
        records.push_back(record);
    }
    return records;
}

bool SameCorners(const TriangleRecord& a, const TriangleRecord& b, bool exact) {
    for (size_t c = 0; c < 3; ++c) {
        const bool same = exact ? std::memcmp(a.corners[c], b.corners[c], sizeof(VertexState)) == 0
                                : Close(*a.corners[c], *b.corners[c]);
        if (!same) {
            return false;
        }
    }
    return true;
}

// Pairs triangles one to one, exact copies first so that near-duplicate
// vanilla triangles do not take each other's partner; returns how many of
// each side are left over.
std::pair<size_t, size_t> MatchTriangles(std::vector<TriangleRecord>& left,
                                         std::vector<TriangleRecord>& right) {
    std::multimap<std::string, TriangleRecord*> buckets;
    for (TriangleRecord& record : left) {
        buckets.emplace(record.bucket, &record);
    }
    for (const bool exact : {true, false}) {
        for (TriangleRecord& record : right) {
            const auto range = buckets.equal_range(record.bucket);
            for (auto it = range.first; it != range.second && !record.matched; ++it) {
                if (!it->second->matched && SameCorners(*it->second, record, exact)) {
                    it->second->matched = true;
                    record.matched = true;
                }
            }
        }
    }
    // Float drift can move a position across a rounding step (another
    // bucket) or change which corner is the smallest (another rotation); the
    // leftovers are paired within tolerance by material in any rotation.
    for (TriangleRecord& record : right) {
        for (TriangleRecord& other : left) {
            TriangleRecord turned = record;
            for (int turn = 0; turn < 3 && !record.matched; ++turn) {
                if (!other.matched && other.material == record.material &&
                    SameCorners(other, turned, false)) {
                    other.matched = true;
                    record.matched = true;
                }
                std::rotate(turned.corners.begin(), turned.corners.begin() + 1,
                            turned.corners.end());
            }
        }
    }
    const size_t unmatchedRight = static_cast<size_t>(std::count_if(
        right.begin(), right.end(), [](const TriangleRecord& record) { return !record.matched; }));
    const size_t unmatchedLeft = static_cast<size_t>(std::count_if(
        left.begin(), left.end(), [](const TriangleRecord& record) { return !record.matched; }));
    return {unmatchedLeft, unmatchedRight};
}

void CompareFlags(const std::string& where, const GeometryState& a, const GeometryState& b,
                  CompareReport& report) {
    const auto flag = [&](const char* name, bool left, bool right) {
        if (left != right) {
            report.differences.push_back(where + ": " + name + " " + (left ? "set" : "clear") +
                                         " in the DFF, " + (right ? "set" : "clear") +
                                         " in the glb");
        }
    };
    flag("normals", a.normals, b.normals);
    flag("lit", a.lit, b.lit);
    flag("prelight", a.prelit, b.prelit);
    flag("night colours", a.night, b.night);
    flag("modulate (derived from material colours)", a.modulate, b.modulate);
    if (a.texCoordSets != b.texCoordSets || a.pipeline != b.pipeline) {
        report.differences.push_back(where + ": texture coordinate sets or pipeline differ (" +
                                     std::to_string(a.texCoordSets) + " '" + a.pipeline +
                                     "' in the DFF, " + std::to_string(b.texCoordSets) + " '" +
                                     b.pipeline + "' in the glb)");
    }
}

std::set<std::string> UsedMaterials(const GeometryState& geometry) {
    std::set<std::string> keys;
    for (int material : geometry.triangleMaterials) {
        keys.insert(MaterialKey(geometry.materials[static_cast<size_t>(material)]));
    }
    return keys;
}

void CompareMaterials(const std::string& where, const GeometryState& reference,
                      const GeometryState& converted, CompareReport& report) {
    const std::set<std::string> left = UsedMaterials(reference);
    const std::set<std::string> right = UsedMaterials(converted);
    for (const std::string& key : left) {
        if (right.count(key) == 0) {
            report.differences.push_back(where + ": material only in the DFF: " + key);
        }
    }
    for (const std::string& key : right) {
        if (left.count(key) == 0) {
            report.differences.push_back(where + ": material only in the glb: " + key);
        }
    }
}

void CompareVertexCounts(const std::string& where, const VertexCounts& left,
                         const VertexCounts& right, CompareReport& report) {
    if (left.tolerant != right.tolerant) {
        report.differences.push_back(where + ": " + std::to_string(left.tolerant) +
                                     " vertices in the DFF, " + std::to_string(right.tolerant) +
                                     " in the glb");
    } else if (left.exact != right.exact) {
        report.explained.push_back(where + ": " + std::to_string(left.exact) +
                                   " distinct vertices in the DFF, " +
                                   std::to_string(right.exact) +
                                   " in the glb; the extra ones are copies within float drift");
    }
}

}

void CompareGeometry(const std::string& frame, const GeometryState& reference,
                     const GeometryState& converted, CompareReport& report) {
    const std::string where = "mesh " + frame;
    CompareFlags(where, reference, converted, report);
    CompareMaterials(where, reference, converted, report);
    const VertexCounts left = CountVertices(reference);
    const VertexCounts right = CountVertices(converted);
    CompareVertexCounts(where, left, right, report);
    size_t leftDegenerate = 0;
    size_t rightDegenerate = 0;
    std::vector<TriangleRecord> leftTriangles = Triangles(reference, leftDegenerate);
    std::vector<TriangleRecord> rightTriangles = Triangles(converted, rightDegenerate);
    const auto [onlyLeft, onlyRight] = MatchTriangles(leftTriangles, rightTriangles);
    report.summary.push_back(
        where + ": vertices " + std::to_string(reference.vertices.size()) + " -> " +
        std::to_string(converted.vertices.size()) + ", distinct " + std::to_string(left.exact) +
        " -> " + std::to_string(right.exact) + ", within tolerance " +
        std::to_string(left.tolerant) + " -> " + std::to_string(right.tolerant) +
        ", triangles " + std::to_string(reference.triangles.size()) + " -> " +
        std::to_string(converted.triangles.size()));
    if (onlyLeft != 0 || onlyRight != 0 || leftDegenerate != rightDegenerate) {
        report.differences.push_back(
            where + ": " + std::to_string(onlyLeft) + " DFF triangles and " +
            std::to_string(onlyRight) + " glb triangles without a counterpart, degenerate " +
            std::to_string(leftDegenerate) + " -> " + std::to_string(rightDegenerate));
    }
}

}
