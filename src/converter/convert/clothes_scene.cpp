#include "converter/convert/clothes_scene.h"

#include "converter/ascii_text.h"
#include "converter/convert/skeleton_extras.h"
#include "converter/convert/transform.h"
#include "converter/json_writer.h"

#include <algorithm>
#include <set>

namespace convert {

namespace {

constexpr uint32_t kClumpChunk = 0x10;
constexpr size_t kChunkHeader = 12;
constexpr double kIdentityTolerance = 1e-6;
// The glTF name of the joint that carries the hierarchy; the loader names
// its frame after the body shape.
constexpr const char* kRootJointName = "Root";

uint32_t ReadWord(const std::vector<uint8_t>& bytes, size_t offset) {
    return static_cast<uint32_t>(bytes[offset]) | static_cast<uint32_t>(bytes[offset + 1]) << 8 |
           static_cast<uint32_t>(bytes[offset + 2]) << 16 |
           static_cast<uint32_t>(bytes[offset + 3]) << 24;
}

// The clump chunks at the top level of the file; the sector padding of the
// IMG entry after them is skipped.
bool SplitClumps(const std::vector<uint8_t>& dff, std::vector<std::vector<uint8_t>>& clumps,
                 std::string& error) {
    size_t offset = 0;
    while (offset + kChunkHeader <= dff.size() && ReadWord(dff, offset) == kClumpChunk) {
        const size_t size = ReadWord(dff, offset + 4);
        if (size > dff.size() - offset - kChunkHeader) {
            error = "clump " + std::to_string(clumps.size()) + " runs past the end of the file";
            return false;
        }
        const auto begin = dff.begin() + static_cast<std::ptrdiff_t>(offset);
        clumps.emplace_back(begin, begin + static_cast<std::ptrdiff_t>(kChunkHeader + size));
        offset += kChunkHeader + size;
    }
    return true;
}

std::string AtomicFrameName(const SourceModel& model) {
    if (model.atomics.size() != 1 || model.atomics[0].frame < 0 ||
        static_cast<size_t>(model.atomics[0].frame) >= model.frames.size()) {
        return std::string();
    }
    return ToLowerAscii(model.frames[static_cast<size_t>(model.atomics[0].frame)].name);
}

// A stored RwMatrix: right, up, at and position columns, GTA axes.
Matrix4 StoredMatrix(const std::array<uint32_t, 16>& words) {
    Matrix4 matrix;
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 3; ++row) {
            matrix.At(row, column) =
                formats::MatrixFloat(words[static_cast<size_t>(column * 4 + row)]);
        }
    }
    return matrix;
}

bool SameMaterial(const SourceMaterial& a, const SourceMaterial& b) {
    return a.colour.r == b.colour.r && a.colour.g == b.colour.g && a.colour.b == b.colour.b &&
           a.colour.a == b.colour.a && a.ambient == b.ambient && a.specular == b.specular &&
           a.diffuse == b.diffuse && a.textured == b.textured && a.texture == b.texture &&
           a.hasEffects == b.hasEffects && a.hasReflection == b.hasReflection &&
           a.hasSpecularMaterial == b.hasSpecularMaterial;
}

bool SameSkeleton(const SourceModel& a, const SourceModel& b, bool& sameMatrices) {
    if (a.frames.size() != b.frames.size()) {
        return false;
    }
    sameMatrices = true;
    for (size_t i = 0; i < a.frames.size(); ++i) {
        const SourceFrame& left = a.frames[i];
        const SourceFrame& right = b.frames[i];
        if (left.parent != right.parent || left.hasHAnim != right.hasHAnim ||
            left.hanim.id != right.hanim.id ||
            left.hanim.nodes.size() != right.hanim.nodes.size()) {
            return false;
        }
        for (size_t n = 0; n < left.hanim.nodes.size(); ++n) {
            if (left.hanim.nodes[n].id != right.hanim.nodes[n].id) {
                return false;
            }
        }
        sameMatrices = sameMatrices && left.matrix == right.matrix;
    }
    return true;
}

// Blender keeps one face per vertex set, so a triangle that repeats the
// vertices of an earlier one gets its own copies. Returns the vanilla vertex
// of every glb vertex (the copies at the end) and normal's triangles on them.
std::vector<uint32_t> PlanVertices(const SourceGeometry& normal,
                                   std::vector<SourceTriangle>& triangles) {
    std::vector<uint32_t> source(normal.positions.size());
    for (size_t i = 0; i < source.size(); ++i) {
        source[i] = static_cast<uint32_t>(i);
    }
    triangles = normal.triangles;
    std::set<std::array<uint16_t, 3>> seen;
    for (SourceTriangle& triangle : triangles) {
        std::array<uint16_t, 3> corners = triangle.vertices;
        std::sort(corners.begin(), corners.end());
        if (seen.insert(corners).second) {
            continue;
        }
        for (uint16_t& vertex : triangle.vertices) {
            source.push_back(vertex);
            vertex = static_cast<uint16_t>(source.size() - 1);
        }
    }
    return source;
}

template <typename T>
std::vector<T> Gather(const std::vector<T>& values, const std::vector<uint32_t>& source) {
    std::vector<T> result;
    result.reserve(source.size());
    for (uint32_t index : source) {
        result.push_back(values[index]);
    }
    return result;
}

std::vector<float> Vectors(const std::vector<formats::Vec3>& vectors) {
    std::vector<float> values;
    values.reserve(vectors.size() * 3);
    for (const formats::Vec3& vector : vectors) {
        const std::array<float, 3> converted = GtaToGltf(vector.x, vector.y, vector.z);
        values.insert(values.end(), converted.begin(), converted.end());
    }
    return values;
}

std::string MeshExtras(uint32_t format) {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    if ((format & kGeometryNormals) == 0) {
        json.BoolField("normals", false);
    }
    if ((format & kGeometryLight) == 0) {
        json.BoolField("lit", false);
    }
    json.EndObject();
    json.EndObject();
    return json.Text() == R"({"gtasa":{}})" ? std::string() : json.Text();
}

std::string ShapeExtras(BodyShape shape) {
    JsonWriter json(true);
    json.BeginObject();
    json.BeginObjectField("gtasa");
    json.StringField("bodyShape", kBodyShapeNames[shape]);
    json.EndObject();
    json.EndObject();
    return json.Text();
}

class SceneBuilder {
public:
    SceneBuilder(const ClothesModel& source, gltf::Document& target,
                 std::vector<std::string>& conversionNotes)
        : model(source), document(target), notes(conversionNotes) {}

    bool Check(std::string& error) {
        const SourceModel& normal = model.shapes[kShapeNormal];
        if (!ReadClothesSkeleton(normal, skeleton, error)) {
            return false;
        }
        const SourceGeometry& geometry = normal.geometries[0];
        for (size_t shape = 0; shape < kShapeCount; ++shape) {
            const SourceModel& other = model.shapes[shape];
            const SourceGeometry& g = other.geometries[0];
            const std::string label = kBodyShapeNames[shape];
            if (!g.hasSkin || g.morphTargets != 1) {
                error = label + ": the geometry needs a skin and one morph target";
                return false;
            }
            if (g.positions.size() != geometry.positions.size() ||
                g.skin.indices.size() != g.positions.size() ||
                g.normals.size() != geometry.normals.size() ||
                g.texCoords[0].size() != geometry.texCoords[0].size() ||
                g.texCoords[1].size() != geometry.texCoords[1].size()) {
                error = label + ": vertex data differs in size from normal";
                return false;
            }
            if (g.materials.size() != geometry.materials.size()) {
                error = label + ": material count differs from normal";
                return false;
            }
            if (g.format != geometry.format) {
                error = label + ": geometry flags differ from normal";
                return false;
            }
            NoteShape(static_cast<BodyShape>(shape));
        }
        for (const SourceTriangle& triangle : geometry.triangles) {
            for (uint16_t vertex : triangle.vertices) {
                if (vertex >= geometry.positions.size() ||
                    triangle.material >= geometry.materials.size()) {
                    error = "normal has a triangle outside its vertices or materials";
                    return false;
                }
            }
        }
        if (!IsIdentity(FromRwFrame(normal.frames[0].matrix), kIdentityTolerance)) {
            notes.push_back("the clump root frame's transform is dropped; the loader's is "
                            "identity");
        }
        return true;
    }

    void AddNodes(const std::string& item) {
        const SourceModel& normal = model.shapes[kShapeNormal];
        gltf::Node root;
        root.name = item;
        root.extras = RootNodeExtras();
        root.children.clear();
        frameNodes.assign(normal.frames.size(), -1);
        frameNodes[0] = document.AddNode(std::move(root));
        const std::vector<Matrix4> worlds = BindPose();
        for (size_t frame = 1; frame < normal.frames.size(); ++frame) {
            const SourceFrame& source = normal.frames[frame];
            gltf::Node node;
            node.name = static_cast<int>(frame) == skeleton.hierarchyFrame ? kRootJointName
                                                                           : source.name;
            node.extras = JointNodeExtras(source.hanim.id);
            const size_t parent = static_cast<size_t>(source.parent);
            SetJointTransform(Multiply(InverseAffine(worlds[parent]), worlds[frame]), node);
            frameNodes[frame] = document.AddNode(std::move(node));
            document.nodes[static_cast<size_t>(frameNodes[parent])].children.push_back(
                frameNodes[frame]);
        }
        document.sceneName = item;
        document.sceneNodes = {frameNodes[0]};
    }

    void AddSkin(const std::string& item) {
        const formats::Skin& skin = model.shapes[kShapeNormal].geometries[0].skin;
        gltf::Skin result;
        result.name = item;
        std::vector<float> inverseBinds;
        for (size_t i = 0; i < skeleton.nodeFrames.size(); ++i) {
            result.joints.push_back(frameNodes[static_cast<size_t>(skeleton.nodeFrames[i])]);
            const Matrix4 inverse = GtaToGltf(StoredMatrix(skin.inverseBindMatrices[i]));
            for (double value : inverse.m) {
                inverseBinds.push_back(static_cast<float>(value));
            }
        }
        result.inverseBindMatrices =
            document.AddFloatAccessor(inverseBinds, gltf::AccessorType::Mat4, false);
        document.skins.push_back(std::move(result));
    }

    bool AddMeshes(const std::string& item, MaterialBuilder& materials, std::string& error) {
        const SourceGeometry& normal = model.shapes[kShapeNormal].geometries[0];
        std::vector<SourceTriangle> triangles;
        const std::vector<uint32_t> source = PlanVertices(normal, triangles);
        if (source.size() > normal.positions.size()) {
            notes.push_back(std::to_string((source.size() - normal.positions.size()) / 3) +
                            " triangles repeat the vertices of another; their vertices are "
                            "copied in all three meshes, _VERTEX_ID keeps the vanilla index");
        }
        if (source.size() > 0xFFFF) {
            error = "more than 65535 vertices after copying";
            return false;
        }
        std::vector<int> indexAccessors;
        std::vector<int> materialIndices;
        for (size_t slot = 0; slot < normal.materials.size(); ++slot) {
            std::vector<uint32_t> indices;
            for (const SourceTriangle& triangle : triangles) {
                if (triangle.material == slot) {
                    indices.insert(indices.end(), triangle.vertices.begin(),
                                   triangle.vertices.end());
                }
            }
            if (indices.empty()) {
                error = "material " + std::to_string(slot) +
                        " has no triangles; a clothes mesh keeps every material slot";
                return false;
            }
            int material = -1;
            if (!materials.MaterialFor(normal.materials[slot],
                                       "material " + std::to_string(slot), material, error)) {
                return false;
            }
            indexAccessors.push_back(document.AddIndexAccessor(indices, source.size()));
            materialIndices.push_back(material);
        }
        std::vector<float> vertexIds;
        for (uint32_t index : source) {
            vertexIds.push_back(static_cast<float>(index));
        }
        const int vertexIdAccessor =
            document.AddFloatAccessor(vertexIds, gltf::AccessorType::Scalar, false);
        for (size_t shape = 0; shape < kShapeCount; ++shape) {
            gltf::Mesh mesh;
            mesh.name = kBodyShapeNames[shape];
            const std::vector<gltf::Attribute> attributes =
                Attributes(model.shapes[shape].geometries[0], source, vertexIdAccessor);
            for (size_t slot = 0; slot < indexAccessors.size(); ++slot) {
                gltf::Primitive primitive;
                primitive.attributes = attributes;
                primitive.indices = indexAccessors[slot];
                primitive.material = materialIndices[slot];
                mesh.primitives.push_back(primitive);
            }
            mesh.extras = MeshExtras(normal.format);
            document.meshes.push_back(std::move(mesh));
            gltf::Node node;
            node.name = item + " " + kBodyShapeNames[shape];
            node.mesh = static_cast<int>(document.meshes.size() - 1);
            node.skin = 0;
            node.extras = ShapeExtras(static_cast<BodyShape>(shape));
            const int index = document.AddNode(std::move(node));
            document.nodes[static_cast<size_t>(frameNodes[0])].children.push_back(index);
        }
        return true;
    }

private:
    // The joints stand in the skin's bind pose (the inverse of each inverse
    // bind matrix), so the meshes are bound in the joints' rest space and an
    // editor that rebinds to the rest pose leaves the vertices where the
    // clothes builder, which skins with the player's matrices, needs them.
    // The clumps' own frame transforms are never read by the builder.
    std::vector<Matrix4> BindPose() const {
        const SourceModel& normal = model.shapes[kShapeNormal];
        const formats::Skin& skin = normal.geometries[0].skin;
        std::vector<Matrix4> worlds(normal.frames.size());
        for (size_t node = 0; node < skeleton.nodeFrames.size(); ++node) {
            worlds[static_cast<size_t>(skeleton.nodeFrames[node])] =
                InverseAffine(StoredMatrix(skin.inverseBindMatrices[node]));
        }
        return worlds;
    }

    void NoteShape(BodyShape shape) {
        const SourceModel& normal = model.shapes[kShapeNormal];
        const SourceModel& other = model.shapes[shape];
        const std::string label = kBodyShapeNames[shape];
        const SourceGeometry& g = other.geometries[0];
        size_t repeated = 0;
        for (size_t v = 0; v < g.skin.indices.size(); ++v) {
            bool twice = false;
            for (size_t i = 0; i < 4; ++i) {
                for (size_t j = i + 1; j < 4; ++j) {
                    twice = twice || (g.skin.weights[v][i] != 0.0f &&
                                      g.skin.weights[v][j] != 0.0f &&
                                      g.skin.indices[v][i] == g.skin.indices[v][j]);
                }
            }
            repeated += twice ? 1 : 0;
        }
        if (repeated > 0) {
            notes.push_back(label + ": " + std::to_string(repeated) +
                            " vertices list a bone twice; kept as stored, the clothes builder "
                            "sums them");
        }
        if (shape == kShapeNormal) {
            return;
        }
        bool sameMatrices = true;
        if (!SameSkeleton(normal, other, sameMatrices)) {
            notes.push_back(label + ": its frames or hierarchy differ from normal's; the glb "
                            "keeps normal's, the clothes builder reads only normal's hierarchy");
        } else if (!sameMatrices) {
            notes.push_back(label + ": its frame transforms differ from normal's; the glb keeps "
                            "normal's, the clothes builder never reads them");
        }
        if (g.skin.inverseBindMatrices != normal.geometries[0].skin.inverseBindMatrices) {
            notes.push_back(label + ": its inverse bind matrices differ from normal's; the glb "
                            "keeps normal's, the clothes builder skins with the player's");
        }
        for (size_t m = 0; m < g.materials.size(); ++m) {
            if (!SameMaterial(g.materials[m], normal.geometries[0].materials[m])) {
                notes.push_back(label + ": material " + std::to_string(m) +
                                " differs from normal's; the glb keeps normal's, the clothes "
                                "builder reads only vertex data of this shape");
            }
        }
        if (g.triangles.size() != normal.geometries[0].triangles.size() ||
            !std::equal(g.triangles.begin(), g.triangles.end(),
                        normal.geometries[0].triangles.begin(),
                        [](const SourceTriangle& a, const SourceTriangle& b) {
                            return a.vertices == b.vertices && a.material == b.material;
                        })) {
            notes.push_back(label + ": its triangles differ from normal's; the glb holds normal's, "
                            "the only ones the clothes builder reads");
        }
    }

    std::vector<gltf::Attribute> Attributes(const SourceGeometry& geometry,
                                            const std::vector<uint32_t>& source,
                                            int vertexIdAccessor) {
        std::vector<gltf::Attribute> attributes;
        attributes.push_back({"POSITION", document.AddFloatAccessor(
                                              Vectors(Gather(geometry.positions, source)),
                                              gltf::AccessorType::Vec3, true)});
        if ((geometry.format & kGeometryNormals) != 0 && !geometry.normals.empty()) {
            attributes.push_back({"NORMAL", document.AddFloatAccessor(
                                                Vectors(Gather(geometry.normals, source)),
                                                gltf::AccessorType::Vec3, false)});
        }
        for (size_t set = 0; set < geometry.texCoords.size(); ++set) {
            if (geometry.texCoords[set].empty()) {
                continue;
            }
            std::vector<float> values;
            for (const formats::Vec2& uv : Gather(geometry.texCoords[set], source)) {
                values.push_back(uv.x);
                values.push_back(uv.y);
            }
            attributes.push_back({"TEXCOORD_" + std::to_string(set),
                                  document.AddFloatAccessor(values, gltf::AccessorType::Vec2,
                                                            false)});
        }
        std::vector<uint8_t> joints;
        std::vector<float> weights;
        for (uint32_t index : source) {
            const std::array<uint8_t, 4>& bones = geometry.skin.indices[index];
            const std::array<float, 4>& amounts = geometry.skin.weights[index];
            joints.insert(joints.end(), bones.begin(), bones.end());
            weights.insert(weights.end(), amounts.begin(), amounts.end());
        }
        attributes.push_back(
            {"JOINTS_0", document.AddByteAccessor(joints, gltf::AccessorType::Vec4, false)});
        attributes.push_back(
            {"WEIGHTS_0", document.AddFloatAccessor(weights, gltf::AccessorType::Vec4, false)});
        attributes.push_back({"_VERTEX_ID", vertexIdAccessor});
        return attributes;
    }

    const ClothesModel& model;
    gltf::Document& document;
    std::vector<std::string>& notes;
    ClothesSkeleton skeleton;
    // glTF node of every frame of the normal clump; frame 0 is the root.
    std::vector<int> frameNodes;
};

}

bool LoadClothesModel(LibrwSession& session, const std::vector<uint8_t>& dff,
                      ClothesModel& model, std::string& error) {
    std::vector<std::vector<uint8_t>> clumps;
    if (!SplitClumps(dff, clumps, error)) {
        return false;
    }
    if (clumps.size() != kShapeCount) {
        error = std::to_string(clumps.size()) + " clumps; a clothes DFF has three";
        return false;
    }
    std::array<bool, kShapeCount> found{};
    for (std::vector<uint8_t>& bytes : clumps) {
        SourceModel clump;
        if (!LoadSourceModel(session, bytes, clump, error)) {
            return false;
        }
        const std::string name = AtomicFrameName(clump);
        size_t shape = 0;
        while (shape < kShapeCount && name != kBodyShapeNames[shape]) {
            ++shape;
        }
        if (shape == kShapeCount || found[shape] || clump.geometries.size() != 1) {
            error = "a clump's atomic frame is '" + name +
                    "'; the three clumps need one atomic each on frames named normal, fat and "
                    "ripped";
            return false;
        }
        found[shape] = true;
        model.shapes[shape] = std::move(clump);
    }
    return true;
}

bool ReadClothesSkeleton(const SourceModel& model, ClothesSkeleton& skeleton, std::string& error) {
    if (model.frames.empty() || model.frames[0].parent != -1 ||
        (model.frames[0].hasHAnim && model.frames[0].hanim.id != -1)) {
        error = "frame 0 is not an unnumbered clump root";
        return false;
    }
    std::set<int32_t> ids;
    for (size_t frame = 1; frame < model.frames.size(); ++frame) {
        const SourceFrame& source = model.frames[frame];
        if (!source.hasHAnim || source.hanim.id < 0 || !ids.insert(source.hanim.id).second) {
            error = "frame " + std::to_string(frame) + " '" + source.name +
                    "' has no bone ID or repeats one";
            return false;
        }
        if (!source.hanim.nodes.empty()) {
            skeleton.hierarchyFrame = static_cast<int>(frame);
        }
    }
    if (skeleton.hierarchyFrame < 0 || model.atomics.empty() ||
        model.atomics[0].frame != skeleton.hierarchyFrame) {
        error = "the atomic does not hang on the frame that carries the HAnim hierarchy";
        return false;
    }
    const std::vector<formats::HAnimNode>& nodes =
        model.frames[static_cast<size_t>(skeleton.hierarchyFrame)].hanim.nodes;
    for (const formats::HAnimNode& node : nodes) {
        for (size_t frame = 1; frame < model.frames.size(); ++frame) {
            if (model.frames[frame].hanim.id == node.id) {
                skeleton.nodeFrames.push_back(static_cast<int>(frame));
            }
        }
    }
    const formats::Skin& skin = model.geometries[0].skin;
    if (skeleton.nodeFrames.size() != nodes.size() || nodes.size() + 1 != model.frames.size() ||
        skin.boneCount != nodes.size() || skin.inverseBindMatrices.size() != nodes.size()) {
        error = "the hierarchy has " + std::to_string(nodes.size()) + " nodes, the clump " +
                std::to_string(model.frames.size() - 1) + " bone frames and the skin " +
                std::to_string(skin.boneCount) + " bones; they must match";
        return false;
    }
    if (skeleton.nodeFrames[0] != skeleton.hierarchyFrame) {
        error = "the hierarchy's first node is not the frame that carries it";
        return false;
    }
    return true;
}

uint32_t DerivedNodeFlags(const std::vector<int>& parents, size_t node) {
    uint32_t flags = 0;
    for (size_t other = node + 1; other < parents.size(); ++other) {
        flags |= parents[other] == parents[node] ? formats::kHAnimPush : 0;
    }
    const bool leaf = std::find(parents.begin(), parents.end(), static_cast<int>(node)) ==
                      parents.end();
    return flags | (leaf ? formats::kHAnimPop : 0);
}

std::vector<int> NodeParents(const SourceModel& model, const ClothesSkeleton& skeleton) {
    std::vector<int> parents;
    for (int frame : skeleton.nodeFrames) {
        const int parentFrame = model.frames[static_cast<size_t>(frame)].parent;
        const auto found =
            std::find(skeleton.nodeFrames.begin(), skeleton.nodeFrames.end(), parentFrame);
        parents.push_back(found == skeleton.nodeFrames.end()
                              ? -1
                              : static_cast<int>(found - skeleton.nodeFrames.begin()));
    }
    return parents;
}

bool BuildClothesScene(const ClothesModel& model, const std::string& item,
                       MaterialBuilder& materials, gltf::Document& document,
                       std::vector<std::string>& notes, std::string& error) {
    SceneBuilder builder(model, document, notes);
    if (!builder.Check(error)) {
        return false;
    }
    const SourceModel& normal = model.shapes[kShapeNormal];
    ClothesSkeleton skeleton;
    ReadClothesSkeleton(normal, skeleton, error);
    const std::vector<int> parents = NodeParents(normal, skeleton);
    const std::vector<formats::HAnimNode>& nodes =
        normal.frames[static_cast<size_t>(skeleton.hierarchyFrame)].hanim.nodes;
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].index != static_cast<int32_t>(i) ||
            nodes[i].flags != DerivedNodeFlags(parents, i)) {
            notes.push_back("HAnim node " + std::to_string(i) + " (bone " +
                            std::to_string(nodes[i].id) +
                            "): index or push/pop flags differ from the ones the loader derives");
        }
    }
    const formats::HAnimFrame& hierarchy =
        normal.frames[static_cast<size_t>(skeleton.hierarchyFrame)].hanim;
    if (hierarchy.hierarchyFlags != 0 || hierarchy.keyFrameSize != 36) {
        notes.push_back("HAnim hierarchy flags and key frame size are not stored; the loader "
                        "writes 0 and 36");
    }
    builder.AddNodes(item);
    builder.AddSkin(item);
    return builder.AddMeshes(item, materials, error);
}

}
