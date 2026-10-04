#include "converter/verify/collision_image.h"

#include <algorithm>
#include <cstdio>

namespace verify {
namespace {

constexpr uint32_t kFlagNotEmpty = 2;
constexpr uint32_t kFlagFaceGroups = 8;

std::string Exact(float value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.9g", value);
    return buffer;
}

std::string Vector(const formats::Vec3& v) {
    return "(" + Exact(v.x) + " " + Exact(v.y) + " " + Exact(v.z) + ")";
}

// The int16 the engine keeps for a vertex coordinate: COL2 and later store
// it; the COL1 loader (0x537580) multiplies by 128 and cuts toward zero
// (_ftol 0x821B40).
int Steps(float value, uint32_t version) {
    const float scaled = value * 128.0f;
    return version >= 2 ? static_cast<int>(scaled)
                        : static_cast<int16_t>(static_cast<int32_t>(scaled));
}

std::string Byte(int value) {
    return value < 0 ? "?" : std::to_string(value);
}

// CColSurface as kept: the COL1 loader passes bytes 0, 1 and 3 to
// CColSphere::Set (0x40FD10) and CColBox::Set (0x40EE70) as material, piece
// and lighting and never writes the fourth byte.
std::string Surface(const formats::ColSurface& surface, uint32_t version, bool fourthKept) {
    const int lighting = version >= 2 ? surface.brightness : surface.light;
    const int fourth = version >= 2 && fourthKept ? surface.light : -1;
    return "surf=" + std::to_string(surface.material) + "," + std::to_string(surface.flag) +
           "," + std::to_string(lighting) + "," + Byte(fourth);
}

void FaceLines(const char* label, const std::vector<formats::Vec3>& vertices,
               const std::vector<formats::ColFace>& faces, uint32_t version,
               std::vector<std::string>& lines) {
    for (const formats::ColFace& face : faces) {
        std::string line = label;
        for (const uint32_t corner : face.vertices) {
            const formats::Vec3& v = vertices[corner];
            line += " " + std::to_string(Steps(v.x, version)) + "," +
                    std::to_string(Steps(v.y, version)) + "," +
                    std::to_string(Steps(v.z, version));
        }
        line += " m=" + std::to_string(face.surface.material) +
                " l=" + std::to_string(face.surface.light);
        lines.push_back(line);
    }
}

bool GroupsHold(const formats::ColModel& model) {
    for (const formats::ColFaceGroup& group : model.faceGroups) {
        for (uint32_t f = group.first; f <= group.last; ++f) {
            for (const uint32_t corner : model.faces[f].vertices) {
                const formats::Vec3& v = model.vertices[corner];
                if (v.x < group.min.x || v.y < group.min.y || v.z < group.min.z ||
                    v.x > group.max.x || v.y > group.max.y || v.z > group.max.z) {
                    return false;
                }
            }
        }
    }
    return true;
}

}  // namespace

CollisionImage DescribeCollision(const formats::ColModel& model, CollisionPath path) {
    CollisionImage image;
    image.present = true;
    const uint32_t version = model.version;
    const bool hasVolumes = version >= 2
                                ? (model.flags & kFlagNotEmpty) != 0
                                : !model.spheres.empty() || !model.boxes.empty() ||
                                      !model.faces.empty();
    // The COL2 and later loaders keep no CCollisionData for an entry that is
    // only its header.
    const bool hasData = version < 2 || !model.spheres.empty() || !model.boxes.empty() ||
                         !model.lines.empty() || !model.vertices.empty() ||
                         !model.faces.empty() || !model.shadowFaces.empty() ||
                         model.paddingBytes > 0;
    const bool groups = path == CollisionPath::kArchive && version >= 2 &&
                        (model.flags & kFlagFaceGroups) != 0;
    const bool shadowInfo = version >= 3 && !model.shadowFaces.empty();
    image.lines.push_back("bounds " + Vector(model.boundsMin) + " " + Vector(model.boundsMax) +
                          " sphere " + Vector(model.sphereCentre) + " r=" +
                          Exact(model.sphereRadius) + " volumes=" + std::to_string(hasVolumes) +
                          " data=" + std::to_string(hasData));
    if (!hasData) {
        return image;
    }
    image.lines.push_back(
        "lines=" + std::to_string(version >= 2 ? model.lines.size() : 0) +
        " facegroups=" + std::to_string(groups) + " shadow=" + std::to_string(shadowInfo));
    const bool boxByteKept = path == CollisionPath::kArchive;
    for (const formats::ColSphere& sphere : model.spheres) {
        image.lines.push_back("sphere " + Vector(sphere.centre) + " r=" + Exact(sphere.radius) +
                              " " + Surface(sphere.surface, version, true));
    }
    for (const formats::ColBox& box : model.boxes) {
        image.lines.push_back("box " + Vector(box.min) + " " + Vector(box.max) + " " +
                              Surface(box.surface, version, boxByteKept));
    }
    FaceLines("face", model.vertices, model.faces, version, image.lines);
    if (shadowInfo) {
        FaceLines("shadow", model.shadowVertices, model.shadowFaces, version, image.lines);
    }
    if (groups) {
        for (const formats::ColFaceGroup& group : model.faceGroups) {
            image.groups.push_back({group.first, group.last});
        }
        image.groupsHold = GroupsHold(model);
    }
    return image;
}

void CompareCollisionImages(const CollisionImage& vanilla, const CollisionImage& compiled,
                            std::vector<std::string>& differences,
                            std::vector<std::string>& explained,
                            std::vector<std::string>& summary) {
    if (vanilla.present != compiled.present) {
        differences.push_back("collision present only on one side");
        return;
    }
    if (!vanilla.present) {
        return;
    }
    size_t differing = 0;
    size_t unwritten = 0;
    const size_t count = std::max(vanilla.lines.size(), compiled.lines.size());
    for (size_t i = 0; i < count; ++i) {
        const std::string a = i < vanilla.lines.size() ? vanilla.lines[i] : "(none)";
        const std::string b = i < compiled.lines.size() ? compiled.lines[i] : "(none)";
        if (a == b) {
            continue;
        }
        // A byte the game never writes holds whatever the allocation held.
        const size_t open = a.rfind(",?");
        if (open != std::string::npos && open + 2 == a.size() &&
            b.compare(0, open + 1, a, 0, open + 1) == 0) {
            ++unwritten;
            continue;
        }
        if (differing++ == 0) {
            differences.push_back("collision line " + std::to_string(i) + ": " + a + " vs " + b);
        }
    }
    if (differing > 1) {
        differences.push_back("collision: " + std::to_string(differing) + " of " +
                              std::to_string(count) + " lines differ");
    }
    if (unwritten > 0) {
        explained.push_back("collision: the fourth surface byte of " +
                            std::to_string(unwritten) +
                            " COL1 shapes, which the game never writes (0x537580)");
    }
    if (!compiled.groupsHold) {
        differences.push_back("collision: a compiled face group box misses a corner");
    }
    size_t equal = 0;
    for (const std::array<uint16_t, 2>& range : compiled.groups) {
        for (const std::array<uint16_t, 2>& other : vanilla.groups) {
            equal += range == other ? 1 : 0;
        }
    }
    summary.push_back("collision: " + std::to_string(vanilla.lines.size()) +
                      " lines in order; face groups " + std::to_string(vanilla.groups.size()) +
                      " -> " + std::to_string(compiled.groups.size()) + ", " +
                      std::to_string(equal) + " ranges equal");
}

}  // namespace verify
