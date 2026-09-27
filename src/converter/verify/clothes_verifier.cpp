#include "converter/verify/clothes_verifier.h"

#include "converter/convert/clothes_command.h"
#include "converter/convert/clothes_converter.h"
#include "converter/convert/clothes_scene.h"
#include "converter/ascii_text.h"
#include "converter/file_io.h"
#include "converter/verify/clothes_glb.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace verify {

namespace {

constexpr double kInverseBindTolerance = 1e-4;
constexpr double kBindSpaceTolerance = 1e-4;
// Rounding an editor's round trip may add: positions in metres, normal and
// texture coordinate components, weights.
constexpr float kPositionTolerance = 1e-4f;
constexpr float kNormalTolerance = 0.02f;
constexpr float kTexCoordTolerance = 1e-5f;
constexpr float kWeightTolerance = 1e-3f;
// Blender's glTF exporter skips vertex group weights at or below this.
constexpr float kPrunedWeight = 1e-4f;
// Filter and addressing the loader gives clothes textures: point, wrap, wrap.
constexpr uint32_t kClothesTextureFilter = 0x1101;
constexpr uint32_t kFormatA8R8G8B8 = 21;
constexpr uint32_t kFormatX8R8G8B8 = 22;

struct Report {
    std::vector<std::string> summary;
    std::vector<std::string> explained;
    std::vector<std::string> differences;
};

// Largest difference between the glb's values and the vanilla ones, and the
// number of vertices with any difference.
struct Drift {
    size_t vertices = 0;
    float largest = 0.0f;
};

template <size_t N>
Drift Compare(const std::vector<std::array<float, N>>& glb, const std::vector<float>& flat,
              size_t count) {
    Drift drift;
    for (size_t v = 0; v < count; ++v) {
        bool differs = false;
        for (size_t i = 0; i < N; ++i) {
            const float delta = std::fabs(glb[v][i] - flat[v * N + i]);
            differs = differs || delta != 0.0f;
            drift.largest = std::max(drift.largest, delta);
        }
        drift.vertices += differs ? 1 : 0;
    }
    return drift;
}

std::vector<float> Flatten(const std::vector<formats::Vec3>& values) {
    std::vector<float> flat;
    for (const formats::Vec3& value : values) {
        flat.insert(flat.end(), {value.x, value.y, value.z});
    }
    return flat;
}

std::vector<float> Flatten(const std::vector<formats::Vec2>& values) {
    std::vector<float> flat;
    for (const formats::Vec2& value : values) {
        flat.insert(flat.end(), {value.x, value.y});
    }
    return flat;
}

// Values an editor rounds within the tolerance are explained; the converter's
// own output must match exactly.
void CheckDrift(const std::string& what, const Drift& drift, float tolerance, size_t count,
                Report& report) {
    if (drift.vertices == 0) {
        return;
    }
    const std::string text = what + ": " + std::to_string(drift.vertices) + " of " +
                             std::to_string(count) + " vertices differ by at most " +
                             std::to_string(drift.largest);
    if (drift.largest <= tolerance) {
        report.explained.push_back(text + " (float rounding of an editor round trip)");
    } else {
        report.differences.push_back(text);
    }
}

// The influences of a vertex as (bone ID, weight), zero weights skipped, in
// slot order.
using Influences = std::vector<std::pair<int32_t, float>>;

Influences VertexInfluences(const std::array<uint8_t, 4>& indices,
                            const std::array<float, 4>& weights,
                            const std::vector<int32_t>& boneIds) {
    Influences influences;
    for (size_t i = 0; i < 4; ++i) {
        if (weights[i] != 0.0f) {
            influences.push_back({indices[i] < boneIds.size() ? boneIds[indices[i]] : -1,
                                  weights[i]});
        }
    }
    return influences;
}

bool SameBones(const Influences& left, const Influences& right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (size_t i = 0; i < left.size(); ++i) {
        if (left[i].first != right[i].first) {
            return false;
        }
    }
    return true;
}

// Skin data by bone ID, since the glb's joint order may differ from the
// vanilla hierarchy's node order.
void CompareSkin(const convert::SourceGeometry& vanilla, const std::vector<int32_t>& nodeIds,
                 const ClothesShape& glb, const std::vector<int32_t>& boneIds,
                 const std::string& label, Report& report) {
    size_t reordered = 0;
    size_t pruned = 0;
    size_t different = 0;
    float largest = 0.0f;
    for (size_t v = 0; v < vanilla.positions.size(); ++v) {
        Influences left = VertexInfluences(vanilla.skin.indices[v], vanilla.skin.weights[v],
                                           nodeIds);
        Influences right = VertexInfluences(glb.joints[v], glb.weights[v], boneIds);
        if (left == right) {
            continue;
        }
        std::sort(left.begin(), left.end());
        std::sort(right.begin(), right.end());
        if (!SameBones(left, right)) {
            left.erase(std::remove_if(left.begin(), left.end(),
                                      [](const std::pair<int32_t, float>& influence) {
                                          return influence.second <= kPrunedWeight;
                                      }),
                       left.end());
            pruned += SameBones(left, right) ? 1 : 0;
            different += SameBones(left, right) ? 0 : 1;
            continue;
        }
        for (size_t i = 0; i < left.size(); ++i) {
            largest = std::max(largest, std::fabs(left[i].second - right[i].second));
        }
        ++reordered;
    }
    if (different > 0) {
        report.differences.push_back(label + ": " + std::to_string(different) +
                                     " vertices have other bones or weights");
    }
    if (pruned > 0) {
        report.explained.push_back(label + ": " + std::to_string(pruned) +
                                   " vertices lost influences of 1e-4 or less (Blender's "
                                   "exporter drops them; at most 0.1 mm per metre of bone travel)");
    }
    if (reordered > 0) {
        CheckDrift(label + " skin weights (bones the same, order or weights changed)",
                   {reordered, largest}, kWeightTolerance, vanilla.positions.size(), report);
    }
}

void CompareVertices(const convert::SourceGeometry& vanilla, const std::vector<int32_t>& nodeIds,
                     const ClothesShape& glb, const std::vector<int32_t>& boneIds,
                     const std::string& label, Report& report) {
    const size_t count = vanilla.positions.size();
    if (glb.positions.size() != count) {
        report.differences.push_back(label + ": " + std::to_string(glb.positions.size()) +
                                     " vertices, vanilla " + std::to_string(count));
        return;
    }
    if (!glb.vertexIds) {
        report.differences.push_back(label + ": no _VERTEX_ID; vertex order is not checked");
    }
    CheckDrift(label + " positions", Compare(glb.positions, Flatten(vanilla.positions), count),
               kPositionTolerance, count, report);
    if (glb.normals.size() != vanilla.normals.size()) {
        report.differences.push_back(label + ": normals present in one file only");
    } else if (!vanilla.normals.empty()) {
        CheckDrift(label + " normals", Compare(glb.normals, Flatten(vanilla.normals), count),
                   kNormalTolerance, count, report);
    }
    for (size_t set = 0; set < 2; ++set) {
        const std::string what = label + " texture coordinates " + std::to_string(set);
        if (glb.texCoords[set].size() != vanilla.texCoords[set].size()) {
            report.differences.push_back(what + ": present in one file only");
        } else if (!vanilla.texCoords[set].empty()) {
            CheckDrift(what, Compare(glb.texCoords[set], Flatten(vanilla.texCoords[set]), count),
                       kTexCoordTolerance, count, report);
        }
    }
    CompareSkin(vanilla, nodeIds, glb, boneIds, label, report);
    if (glb.conflicts > 0) {
        CheckDrift(label + " vertex copies (the loader keeps the first)",
                   {glb.conflicts, glb.copyDelta}, kNormalTolerance, count, report);
    }
    report.summary.push_back(label + ": " + std::to_string(count) + " vertices" +
                             (glb.copies > 0 ? " (" + std::to_string(glb.copies) +
                                                   " glb copies restored through _VERTEX_ID)"
                                             : std::string()));
}

bool SameTriangles(const ClothesShape& a, const ClothesShape& b) {
    return a.triangles == b.triangles && a.triangleMaterials == b.triangleMaterials;
}

void CompareTriangles(const convert::ClothesModel& vanilla, const ClothesGlb& glb,
                      Report& report) {
    const convert::SourceGeometry& normal = vanilla.shapes[convert::kShapeNormal].geometries[0];
    const ClothesShape& shape = glb.shapes[convert::kShapeNormal];
    ClothesShape expected;
    for (const convert::SourceTriangle& triangle : normal.triangles) {
        expected.triangles.push_back({triangle.vertices[0], triangle.vertices[1],
                                      triangle.vertices[2]});
        expected.triangleMaterials.push_back(triangle.material);
    }
    if (!SameTriangles(expected, shape)) {
        report.differences.push_back("normal: the triangles or their materials differ from "
                                     "the DFF (" + std::to_string(shape.triangles.size()) +
                                     " against " + std::to_string(normal.triangles.size()) + ")");
    } else {
        report.summary.push_back("normal: " + std::to_string(normal.triangles.size()) +
                                 " triangles in vanilla order and material");
    }
    for (size_t s = convert::kShapeFat; s < convert::kShapeCount; ++s) {
        const std::string label = convert::kBodyShapeNames[s];
        if (!SameTriangles(glb.shapes[s], shape)) {
            report.differences.push_back(label + ": its index buffers differ from normal's");
        }
        const convert::SourceGeometry& own = vanilla.shapes[s].geometries[0];
        ClothesShape stored;
        for (const convert::SourceTriangle& triangle : own.triangles) {
            stored.triangles.push_back({triangle.vertices[0], triangle.vertices[1],
                                        triangle.vertices[2]});
            stored.triangleMaterials.push_back(triangle.material);
        }
        if (!SameTriangles(stored, expected)) {
            report.explained.push_back(label + ": the DFF's own triangles differ from normal's; "
                                       "the clothes builder draws normal's only");
        }
    }
}

void CompareMaterials(const convert::SourceGeometry& normal, const ClothesGlb& glb,
                      Report& report) {
    if (glb.materials.size() != normal.materials.size()) {
        report.differences.push_back("normal: " + std::to_string(glb.materials.size()) +
                                     " primitives for " +
                                     std::to_string(normal.materials.size()) + " materials");
        return;
    }
    for (size_t m = 0; m < normal.materials.size(); ++m) {
        const convert::SourceMaterial& vanilla = normal.materials[m];
        const ClothesMaterial& converted = glb.materials[m];
        const std::array<uint8_t, 4> colour = {vanilla.colour.r, vanilla.colour.g,
                                               vanilla.colour.b, vanilla.colour.a};
        if (converted.colour != colour || converted.ambient != vanilla.ambient ||
            converted.diffuse != vanilla.diffuse || converted.specular != vanilla.specular ||
            converted.textured != vanilla.textured) {
            report.differences.push_back("material " + std::to_string(m) +
                                         ": colour, surface properties or texture differ");
        }
        const formats::ReflectionMaterial& reflection = vanilla.reflection;
        const std::array<float, 5> reflectionValues = {reflection.scaleX, reflection.scaleY,
                                                       reflection.offsetX, reflection.offsetY,
                                                       reflection.shininess};
        if (converted.reflection != vanilla.hasReflection ||
            (vanilla.hasReflection && converted.reflectionValues != reflectionValues)) {
            report.differences.push_back("material " + std::to_string(m) +
                                         ": the reflection plugin differs");
        }
        if (vanilla.hasEffects || vanilla.hasSpecularMaterial) {
            report.differences.push_back("material " + std::to_string(m) +
                                         " has plugins the clothes check does not compare");
        }
    }
    report.summary.push_back(std::to_string(normal.materials.size()) + " materials");
}

// The clothes builder skins the item with the player's matrices, so the loader
// moves meshes bound in another space (Blender binds in its own) back into
// the joints' rest space; the check does the same.
void AlignBindSpace(ClothesGlb& glb, Report& report) {
    const double drift = convert::MaxDifference(glb.bindChange, convert::Matrix4());
    if (drift <= kBindSpaceTolerance) {
        report.summary.push_back("bound in the joints' rest space (within " +
                                 std::to_string(drift) + ")");
        return;
    }
    convert::Matrix4 rotation = glb.bindChange;
    rotation.At(0, 3) = rotation.At(1, 3) = rotation.At(2, 3) = 0.0;
    const auto apply = [](const convert::Matrix4& matrix, std::array<float, 3>& value) {
        const convert::Vec3d moved =
            convert::TransformPoint(matrix, convert::Vec3d{value[0], value[1], value[2]});
        value = {static_cast<float>(moved.x), static_cast<float>(moved.y),
                 static_cast<float>(moved.z)};
    };
    for (ClothesShape& shape : glb.shapes) {
        for (std::array<float, 3>& position : shape.positions) {
            apply(glb.bindChange, position);
        }
        for (std::array<float, 3>& normal : shape.normals) {
            apply(rotation, normal);
        }
    }
    const convert::Matrix4 back = convert::InverseAffine(glb.bindChange);
    for (convert::Matrix4& inverseBind : glb.inverseBinds) {
        inverseBind = convert::Multiply(inverseBind, back);
    }
    report.explained.push_back("the meshes are bound in another space (by up to " +
                               std::to_string(drift) + "); the loader moves them back into the "
                               "joints' rest space, which the clothes builder skins in");
}

std::vector<int32_t> NodeIds(const convert::SourceModel& normal,
                             const convert::ClothesSkeleton& skeleton) {
    std::vector<int32_t> ids;
    for (const formats::HAnimNode& node :
         normal.frames[static_cast<size_t>(skeleton.hierarchyFrame)].hanim.nodes) {
        ids.push_back(node.id);
    }
    return ids;
}

convert::Matrix4 StoredInverseBind(const std::array<uint32_t, 16>& words) {
    convert::Matrix4 stored;
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 3; ++row) {
            stored.At(row, column) =
                formats::MatrixFloat(words[static_cast<size_t>(column * 4 + row)]);
        }
    }
    return stored;
}

// The joints by bone ID: the same bones with the same parents and inverse
// bind matrices. The loader builds the hierarchy in depth-first order of the
// joints, so another joint order only renumbers the vertices' bone indices.
void CompareHierarchy(const convert::SourceModel& normal, const convert::ClothesSkeleton& skeleton,
                      const ClothesGlb& glb, Report& report) {
    const std::vector<int32_t> ids = NodeIds(normal, skeleton);
    const std::vector<int> parents = convert::NodeParents(normal, skeleton);
    const auto parentId = [](const std::vector<int32_t>& bones, int parent) {
        return parent < 0 ? -1 : bones[static_cast<size_t>(parent)];
    };
    std::vector<std::pair<int32_t, int32_t>> left;
    std::vector<std::pair<int32_t, int32_t>> right;
    for (size_t i = 0; i < ids.size(); ++i) {
        left.push_back({ids[i], parentId(ids, parents[i])});
    }
    for (size_t j = 0; j < glb.boneIds.size(); ++j) {
        right.push_back({glb.boneIds[j], parentId(glb.boneIds, glb.parents[j])});
    }
    std::sort(left.begin(), left.end());
    std::sort(right.begin(), right.end());
    if (left != right) {
        report.differences.push_back("the joints' bone IDs or parents differ from the hierarchy");
        return;
    }
    const formats::HAnimFrame& hanim =
        normal.frames[static_cast<size_t>(skeleton.hierarchyFrame)].hanim;
    if (ids == glb.boneIds) {
        size_t flags = 0;
        for (size_t i = 0; i < hanim.nodes.size(); ++i) {
            flags += hanim.nodes[i].flags != convert::DerivedNodeFlags(glb.parents, i) ? 1 : 0;
        }
        if (flags > 0) {
            report.differences.push_back(std::to_string(flags) +
                                         " hierarchy nodes get other push/pop flags");
        }
    } else {
        report.explained.push_back("the joints are in another order than the vanilla hierarchy "
                                   "nodes; the loader numbers the nodes in the joints' "
                                   "depth-first order and the vertices' bone indices with them");
    }
    double worst = 0.0;
    const formats::Skin& skin = normal.geometries[0].skin;
    for (size_t i = 0; i < ids.size(); ++i) {
        const auto found = std::find(glb.boneIds.begin(), glb.boneIds.end(), ids[i]);
        const size_t joint = static_cast<size_t>(found - glb.boneIds.begin());
        const convert::Matrix4 stored = StoredInverseBind(skin.inverseBindMatrices[i]);
        worst = std::max(worst, convert::MaxDifference(stored, glb.inverseBinds[joint]));
    }
    if (worst > kInverseBindTolerance) {
        report.differences.push_back("inverse bind matrices differ by " + std::to_string(worst));
    }
    report.summary.push_back(std::to_string(ids.size()) + " bones with vanilla parents, inverse "
                             "bind matrices within " + std::to_string(worst));
}

// The clumps' own frame transforms and the fat and ripped skeletons, which
// the glb does not keep: its joints stand in normal's bind pose.
void NoteShapeSkeletons(const convert::ClothesModel& vanilla,
                        const convert::ClothesSkeleton& skeleton, Report& report) {
    const convert::SourceModel& normal = vanilla.shapes[convert::kShapeNormal];
    const formats::Skin& skin = normal.geometries[0].skin;
    std::vector<convert::Matrix4> worlds(normal.frames.size());
    double drift = 0.0;
    for (size_t f = 1; f < normal.frames.size(); ++f) {
        worlds[f] = convert::Multiply(worlds[static_cast<size_t>(normal.frames[f].parent)],
                                      convert::FromRwFrame(normal.frames[f].matrix));
    }
    for (size_t node = 0; node < skeleton.nodeFrames.size(); ++node) {
        const convert::Matrix4 bind =
            convert::InverseAffine(StoredInverseBind(skin.inverseBindMatrices[node]));
        drift = std::max(drift, convert::MaxDifference(
                                    bind, worlds[static_cast<size_t>(skeleton.nodeFrames[node])]));
    }
    if (drift > kBindSpaceTolerance) {
        report.explained.push_back("normal: the frames stand up to " + std::to_string(drift) +
                                   " away from the bind pose; the glb's joints take the bind "
                                   "pose, the clothes builder never reads frame transforms");
    }
    for (size_t s = convert::kShapeFat; s < convert::kShapeCount; ++s) {
        const convert::SourceModel& other = vanilla.shapes[s];
        bool sameTree = other.frames.size() == normal.frames.size();
        bool sameMatrices = sameTree;
        for (size_t f = 0; sameTree && f < normal.frames.size(); ++f) {
            const convert::SourceFrame& a = normal.frames[f];
            const convert::SourceFrame& b = other.frames[f];
            sameTree = a.parent == b.parent && a.hanim.id == b.hanim.id &&
                       a.hanim.nodes.size() == b.hanim.nodes.size();
            for (size_t n = 0; sameTree && n < a.hanim.nodes.size(); ++n) {
                sameTree = a.hanim.nodes[n].id == b.hanim.nodes[n].id;
            }
            sameMatrices = sameMatrices && a.matrix == b.matrix;
        }
        const std::string label = convert::kBodyShapeNames[s];
        if (!sameTree) {
            report.explained.push_back(label + ": its frames or hierarchy differ from normal's and "
                                       "are not kept; the clothes builder reads normal's "
                                       "hierarchy and this shape's bone indices as stored");
        } else if (!sameMatrices ||
                   other.geometries[0].skin.inverseBindMatrices != skin.inverseBindMatrices) {
            report.explained.push_back(label + ": its frame transforms and inverse bind matrices "
                                       "differ from normal's and are not kept; the clothes "
                                       "builder skins with the player's matrices");
        }
    }
}

void CompareManifest(const convert::ClothesUse& use, const std::filesystem::path& path,
                     Report& report) {
    std::vector<uint8_t> bytes;
    std::string error;
    if (!ReadFileBytes(path, bytes, error) ||
        std::string(bytes.begin(), bytes.end()) != convert::BuildClothesManifest(use)) {
        report.differences.push_back("asset.json does not match shopping.dat and clothes.dat");
    } else {
        report.summary.push_back("asset.json: clothing, shopping.dat and clothes.dat uses");
    }
}

bool Print(const Report& report, const std::vector<std::string>& problems) {
    for (const std::string& line : report.summary) {
        std::printf("  %s\n", line.c_str());
    }
    for (const std::string& problem : problems) {
        std::printf("  loader problem: %s\n", problem.c_str());
    }
    for (const std::string& line : report.explained) {
        std::printf("  explained: %s\n", line.c_str());
    }
    for (const std::string& difference : report.differences) {
        std::printf("  DIFFERENCE: %s\n", difference.c_str());
    }
    std::printf("  differences: %zu, explained: %zu, loader problems: %zu\n",
                report.differences.size(), report.explained.size(), problems.size());
    return report.differences.empty() && problems.empty();
}

void CompareTexels(const formats::NativeTexture& native, const std::vector<uint8_t>& rgba,
                   bool alpha, Report& report) {
    const std::vector<uint8_t>& level = native.levels.front();
    size_t different = 0;
    size_t unusedAlpha = 0;
    for (size_t i = 0; i + 3 < level.size() && i + 3 < rgba.size(); i += 4) {
        const bool same = level[i] == rgba[i + 2] && level[i + 1] == rgba[i + 1] &&
                          level[i + 2] == rgba[i] && (!alpha || level[i + 3] == rgba[i + 3]);
        different += same ? 0 : 1;
        unusedAlpha += !alpha && level[i + 3] != 255 ? 1 : 0;
    }
    if (level.size() != rgba.size()) {
        report.differences.push_back("the PNG holds " + std::to_string(rgba.size() / 4) +
                                     " pixels, the raster " + std::to_string(level.size() / 4));
    }
    if (different > 0) {
        report.differences.push_back(std::to_string(different) + " pixels differ");
    }
    if (unusedAlpha > 0) {
        report.differences.push_back(std::to_string(unusedAlpha) +
                                     " pixels of the X8R8G8B8 raster have an X byte other than "
                                     "255, which the loader writes and the builder tests");
    }
}

}

bool VerifyClothesItem(convert::ClothesArchive& archive, LibrwSession& session,
                       const std::string& item, const convert::ClothesUse& use,
                       const std::filesystem::path& outDir,
                       const std::filesystem::path& glbOverride) {
    const std::filesystem::path directory = convert::ClothesItemDirectory(outDir, item);
    const std::filesystem::path glbPath =
        glbOverride.empty() ? directory / std::filesystem::u8path(item + ".glb") : glbOverride;
    std::printf("verify %s/%s: %s\n", convert::kClothesModelsDir, item.c_str(),
                PathToUtf8(glbPath).c_str());
    std::vector<uint8_t> dff;
    convert::ClothesModel vanilla;
    ClothesGlb glb;
    std::vector<std::string> problems;
    std::string error;
    if (!archive.Read(item + ".dff", dff, error) ||
        !convert::LoadClothesModel(session, dff, vanilla, error) ||
        !ReadClothesGlb(glbPath, glb, problems, error)) {
        std::printf("  FAILED: %s\n", error.c_str());
        return false;
    }
    const convert::SourceModel& normal = vanilla.shapes[convert::kShapeNormal];
    convert::ClothesSkeleton skeleton;
    if (!convert::ReadClothesSkeleton(normal, skeleton, error)) {
        std::printf("  FAILED: vanilla skeleton: %s\n", error.c_str());
        return false;
    }
    Report report;
    if (problems.empty()) {
        AlignBindSpace(glb, report);
        const std::vector<int32_t> nodeIds = NodeIds(normal, skeleton);
        for (size_t s = 0; s < convert::kShapeCount; ++s) {
            CompareVertices(vanilla.shapes[s].geometries[0], nodeIds, glb.shapes[s], glb.boneIds,
                            convert::kBodyShapeNames[s], report);
        }
        CompareTriangles(vanilla, glb, report);
        CompareMaterials(normal.geometries[0], glb, report);
        CompareHierarchy(normal, skeleton, glb, report);
        NoteShapeSkeletons(vanilla, skeleton, report);
    }
    CompareManifest(use, directory / "asset.json", report);
    return Print(report, problems);
}

// One texture of the dictionary against its PNG, as the loader builds it.
void CompareTexture(const convert::TextureImage& texture, const std::filesystem::path& path,
                    Report& report) {
    std::vector<uint8_t> png;
    std::vector<uint8_t> rgba;
    uint32_t width = 0;
    uint32_t height = 0;
    bool alpha = false;
    std::string error;
    const std::string label = "texture " + texture.name;
    if (!ReadFileBytes(path, png, error) ||
        !convert::DecodePng(png, width, height, rgba, alpha, error)) {
        report.differences.push_back(label + ": " + error);
        return;
    }
    const formats::NativeTexture& native = texture.native;
    if (!texture.hasNative || native.levels.empty() || native.depth != 32 ||
        (native.direct3dFormat != kFormatA8R8G8B8 && native.direct3dFormat != kFormatX8R8G8B8)) {
        report.differences.push_back(label + ": the raster is not 32-bit A8R8G8B8 or X8R8G8B8, "
                                     "the only formats the loader builds for clothes");
        return;
    }
    if ((native.direct3dFormat == kFormatA8R8G8B8) != alpha) {
        report.differences.push_back(label + ": the PNG's alpha channel does not match the raster");
    }
    if (width != native.width || height != native.height) {
        report.differences.push_back(label + ": the PNG is " + std::to_string(width) + "x" +
                                     std::to_string(height));
    }
    const size_t before = report.differences.size();
    CompareTexels(native, rgba, alpha, report);
    for (size_t i = before; i < report.differences.size(); ++i) {
        report.differences[i] = label + ": " + report.differences[i];
    }
    if (native.levels.size() != 1) {
        report.explained.push_back(label + ": the raster has " +
                                   std::to_string(native.levels.size()) +
                                   " levels; the loader builds one, the builder reads level 0");
    }
    if (native.filterAddressing != kClothesTextureFilter) {
        report.explained.push_back(label + ": filter and addressing differ from the loader's "
                                   "0x1101; the builder's copies set their own");
    }
    report.summary.push_back(label + ": " + std::to_string(width) + "x" + std::to_string(height) +
                             " " + (alpha ? "A8R8G8B8" : "X8R8G8B8"));
}

bool VerifyClothesTexture(convert::ClothesArchive& archive, LibrwSession& session,
                          const std::string& name, const std::filesystem::path& outDir) {
    const std::filesystem::path directory = convert::ClothesTextureDirectory(outDir, name);
    std::printf("verify %s/%s: %s\n", convert::kClothesTexturesDir, name.c_str(),
                PathToUtf8(directory).c_str());
    convert::TextureDictionary dictionary;
    std::string error;
    if (!convert::ReadClothesTexture(archive, session, name, dictionary, error)) {
        std::printf("  FAILED: %s\n", error.c_str());
        return false;
    }
    Report report;
    std::vector<std::string> names;
    for (const convert::TextureImage& texture : dictionary.textures) {
        CompareTexture(texture,
                       directory / std::filesystem::u8path(texture.name + ".png"), report);
        names.push_back(ToLowerAscii(texture.name));
    }
    size_t files = 0;
    std::error_code code;
    for (const auto& entry : std::filesystem::directory_iterator(directory, code)) {
        files += entry.path().extension() == ".png" ? 1 : 0;
    }
    if (files != dictionary.textures.size()) {
        report.differences.push_back(std::to_string(files) + " PNG files for " +
                                     std::to_string(dictionary.textures.size()) + " textures");
    }
    std::vector<std::string> sorted = names;
    std::sort(sorted.begin(), sorted.end());
    if (sorted != names) {
        report.explained.push_back("the dictionary's texture order differs from name order, "
                                   "in which the loader adds them; the builder reads these by "
                                   "name");
    }
    return Print(report, {});
}
int VerifyClothesAssets(const convert::AssetOptions& options) {
    convert::ClothesArchive archive;
    LibrwSession session;
    std::map<std::string, convert::ClothesUse> uses;
    convert::ClothesSelection selection;
    std::string error;
    if (!archive.Open(options.gameDir, error) ||
        !convert::ReadClothesUses(options.gameDir, uses, error) ||
        !convert::SelectClothes(archive, options, selection, error) || !session.Start(error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const std::string& item : selection.items) {
        failures += VerifyClothesItem(archive, session, item, uses[item], options.outDir,
                                      options.glbOverride)
                        ? 0
                        : 1;
    }
    if (options.glbOverride.empty()) {
        for (const std::string& name : selection.textures) {
            failures += VerifyClothesTexture(archive, session, name, options.outDir) ? 0 : 1;
        }
    }
    std::printf("%zu clothes item(s) and %zu texture(s) verified, %d with differences\n",
                selection.items.size(), options.glbOverride.empty() ? selection.textures.size() : 0,
                failures);
    return failures;
}

}
