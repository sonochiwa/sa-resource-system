#include "converter/verify/object_reference.h"

#include "converter/ascii_text.h"
#include "converter/convert/mesh_builder.h"
#include "converter/convert/object_scene.h"
#include "converter/convert/transform.h"
#include "converter/verify/object_effect_keys.h"

#include <cmath>
#include <map>
#include <set>

namespace verify {

namespace {

constexpr uint32_t kSlotEnvMap = 2;

std::array<float, 3> ToArray(const formats::Vec3& vector) {
    return {vector.x, vector.y, vector.z};
}

MaterialState DescribeMaterial(const convert::SourceMaterial& source) {
    MaterialState material;
    material.colour = {source.colour.r, source.colour.g, source.colour.b, source.colour.a};
    material.texture = source.textured ? source.texture : std::string();
    material.textureFilter = source.textured ? LoaderFilterFromRw(source.filterAddressing) : 0;
    material.ambient = source.ambient;
    material.diffuse = source.diffuse;
    material.specular = source.specular;
    for (const formats::MaterialEffectSlot& slot : source.effects.slots) {
        if (source.hasEffects && slot.type == kSlotEnvMap) {
            material.envMap = true;
            material.envTexture = slot.hasTexture[0] ? slot.textures[0] : std::string();
            material.envCoefficient = slot.coefficient;
            material.envFramebufferAlpha = slot.frameBufferAlpha != 0;
        }
    }
    material.reflection = material.envMap && source.hasReflection;
    if (material.reflection) {
        const formats::ReflectionMaterial& r = source.reflection;
        material.reflectionValues = {r.scaleX, r.scaleY, r.offsetX, r.offsetY, r.shininess};
    }
    material.specularMaterial =
        source.hasSpecularMaterial && !source.specularMaterial.texture.empty();
    if (material.specularMaterial) {
        material.specularLevel = source.specularMaterial.level;
        material.specularTexture = source.specularMaterial.texture;
    }
    return material;
}

GeometryState DescribeGeometry(const convert::SourceGeometry& source,
                               const convert::SourceAtomic& atomic,
                               const convert::TextureDictionary& textures) {
    GeometryState geometry;
    geometry.normals = (source.format & convert::kGeometryNormals) != 0;
    geometry.lit = (source.format & convert::kGeometryLight) != 0;
    geometry.prelit = (source.format & convert::kGeometryPrelit) != 0;
    geometry.night = source.night.present && !source.night.colours.empty();
    geometry.texCoordSets = source.texCoordSets > 2 ? 2 : source.texCoordSets;
    const char* pipeline = atomic.hasPipeline ? convert::PipelineName(atomic.pipeline) : nullptr;
    geometry.pipeline = pipeline != nullptr ? pipeline : "";
    for (size_t i = 0; i < source.positions.size(); ++i) {
        VertexState vertex;
        vertex.position = ToArray(source.positions[i]);
        if (geometry.normals && i < source.normals.size()) {
            vertex.normal = ToArray(source.normals[i]);
        }
        for (size_t set = 0; set < 2; ++set) {
            if (i < source.texCoords[set].size()) {
                vertex.texCoords[set] = {source.texCoords[set][i].x, source.texCoords[set][i].y};
            }
        }
        if (geometry.prelit && i < source.prelight.size()) {
            const formats::Rgba& c = source.prelight[i];
            vertex.prelight = {c.r, c.g, c.b, c.a};
        }
        if (geometry.night && i < source.night.colours.size()) {
            const formats::Rgba& c = source.night.colours[i];
            vertex.night = {c.r, c.g, c.b, c.a};
        }
        geometry.vertices.push_back(vertex);
    }
    for (const convert::SourceTriangle& triangle : source.triangles) {
        geometry.triangles.push_back({triangle.vertices[0], triangle.vertices[1],
                                      triangle.vertices[2]});
        geometry.triangleMaterials.push_back(triangle.material);
    }
    for (const convert::SourceMaterial& stored : source.materials) {
        MaterialState material = DescribeMaterial(stored);
        // A texture no dictionary holds reads as none, in the game and in the glb.
        if (material.texture.empty() || textures.Find(material.texture) == nullptr) {
            material.texture.clear();
            material.textureFilter = 0;
        }
        geometry.materials.push_back(material);
    }
    geometry.modulate = NeedsModulate(geometry.materials);
    return geometry;
}

ShapeState DescribeShape(const formats::ColSurface& surface) {
    ShapeState shape;
    shape.surface = surface.material;
    shape.piece = surface.flag;
    shape.lighting = surface.brightness;
    shape.light = surface.light;
    return shape;
}

void DescribeFaces(const std::vector<formats::Vec3>& vertices,
                   const std::vector<formats::ColFace>& faces, uint32_t version,
                   std::vector<FaceState>& out) {
    for (const formats::ColFace& face : faces) {
        FaceState state;
        for (size_t c = 0; c < 3; ++c) {
            state.corners[c] = ToArray(vertices[face.vertices[c]]);
        }
        state.surface = face.surface.material;
        state.lighting = version >= 2 ? face.surface.light : face.surface.brightness;
        out.push_back(state);
    }
}

void DescribeCollision(const formats::ColModel& col, CollisionState& collision) {
    collision.present = true;
    collision.boundsMin = ToArray(col.boundsMin);
    collision.boundsMax = ToArray(col.boundsMax);
    collision.sphereCentre = ToArray(col.sphereCentre);
    collision.sphereRadius = col.sphereRadius;
    for (const formats::ColSphere& sphere : col.spheres) {
        ShapeState shape = DescribeShape(sphere.surface);
        shape.centre = ToArray(sphere.centre);
        shape.radius = sphere.radius;
        collision.spheres.push_back(shape);
    }
    for (const formats::ColBox& box : col.boxes) {
        ShapeState shape = DescribeShape(box.surface);
        shape.centre = {(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f,
                        (box.min.z + box.max.z) * 0.5f};
        shape.size = {box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z};
        collision.boxes.push_back(shape);
    }
    DescribeFaces(col.vertices, col.faces, col.version, collision.faces);
    DescribeFaces(col.shadowVertices, col.shadowFaces, col.version, collision.shadowFaces);
}

void DescribeTextures(const std::vector<GeometryState>& geometries,
                      const convert::TextureDictionary& textures,
                      std::vector<TextureState>& out) {
    std::set<std::string> names;
    std::map<std::string, uint32_t> sampled;
    for (const GeometryState& geometry : geometries) {
        for (const MaterialState& material : geometry.materials) {
            if (!material.texture.empty()) {
                sampled.emplace(ToLowerAscii(material.texture), material.textureFilter);
            }
            for (const std::string* name :
                 {&material.texture, &material.envTexture, &material.specularTexture}) {
                if (!name->empty()) {
                    names.insert(ToLowerAscii(*name));
                }
            }
        }
    }
    for (const std::string& name : names) {
        const convert::TextureImage* image = textures.Find(name);
        if (image == nullptr) {
            continue;
        }
        const auto filter = sampled.find(name);
        out.push_back(TextureState{image->name, filter != sampled.end(),
                                   filter != sampled.end() ? filter->second : 0, image->hasAlpha,
                                   image->width, image->height, image->rgba});
    }
}

uint8_t ColourByte(float value) {
    const float scaled = std::round(value * 255.0f);
    return static_cast<uint8_t>(scaled < 0.0f ? 0.0f : (scaled > 255.0f ? 255.0f : scaled));
}

// The fragment mesh as geometry too, so its textures are described.
GeometryState FragmentMaterials(const formats::Breakable& breakable,
                                const convert::TextureDictionary& textures) {
    GeometryState geometry;
    for (const formats::BreakableMaterial& source : breakable.materials) {
        MaterialState material;
        material.colour = {ColourByte(source.colour.x), ColourByte(source.colour.y),
                           ColourByte(source.colour.z), 255};
        const convert::TextureImage* image = textures.Find(source.texture);
        if (image != nullptr) {
            material.texture = source.texture;
            material.textureFilter = LoaderFilterFromRw(image->filterAddressing);
        }
        geometry.materials.push_back(material);
    }
    return geometry;
}

void DescribeBreakable(const std::string& owner, const formats::Breakable& breakable,
                       const convert::TextureDictionary& textures,
                       std::vector<std::string>& lines) {
    lines.push_back(owner + " rule " + std::to_string(breakable.positionRule));
    for (const formats::BreakableTriangle& triangle : breakable.triangles) {
        std::array<std::array<float, 3>, 3> positions{};
        std::array<std::array<float, 2>, 3> texCoords{};
        std::array<std::array<uint8_t, 4>, 3> colours{};
        for (size_t c = 0; c < 3; ++c) {
            const uint16_t v = triangle.vertices[c];
            positions[c] = ToArray(breakable.positions[v]);
            texCoords[c] = {breakable.texCoords[v].x, breakable.texCoords[v].y};
            const formats::Rgba& colour = breakable.colours[v];
            colours[c] = {colour.r, colour.g, colour.b, colour.a};
        }
        const formats::BreakableMaterial& material = breakable.materials[triangle.material];
        const std::string texture =
            textures.Find(material.texture) != nullptr ? material.texture : std::string();
        lines.push_back(BreakableTriangleKey(
            owner, positions, texCoords, colours, texture,
            {ColourByte(material.colour.x), ColourByte(material.colour.y),
             ColourByte(material.colour.z)}));
    }
}

void DescribeUvAnimations(const std::string& owner, const convert::SourceGeometry& geometry,
                          const GeometryState& described,
                          const std::vector<formats::UvAnimation>& dictionary,
                          std::vector<std::string>& lines) {
    for (size_t m = 0; m < geometry.materials.size(); ++m) {
        const convert::SourceMaterial& material = geometry.materials[m];
        size_t slot = 0;
        for (const formats::UvAnimSlot& reference : material.uvAnimations) {
            for (const formats::UvAnimation& animation : dictionary) {
                if (ToLowerAscii(animation.name) != ToLowerAscii(reference.name)) {
                    continue;
                }
                std::string line = owner + "/" + MaterialKey(described.materials[m]) +
                                   ": slot " + std::to_string(slot++) + " " + animation.name +
                                   " " + ExactNumber(animation.duration);
                for (const formats::UvAnimKeyFrame& frame : animation.frames) {
                    line += " " + ExactNumber(frame.time);
                    for (float value : frame.uv) {
                        line += "," + ExactNumber(value);
                    }
                }
                lines.push_back(line);
                break;
            }
        }
    }
}

void NoteExtraUvSets(const convert::SourceGeometry& geometry, const std::string& name,
                     std::vector<std::string>& explanations) {
    if (geometry.texCoordSets > 2) {
        explanations.push_back("mesh " + name + ": " + std::to_string(geometry.texCoordSets) +
                               " texture coordinate sets, the format keeps two (format.md 3.5)");
    }
}

void AddEffects(const convert::SourceGeometry& geometry, std::vector<std::string>& effects) {
    for (const formats::Effect2d& effect : geometry.effects) {
        effects.push_back(EffectKey(effect));
    }
}

void DescribeAtomicModel(const convert::SourceModel& model,
                         const convert::ModelDefinition& definition,
                         const convert::TextureDictionary& textures, ObjectState& state,
                         std::vector<GeometryState>& fragments,
                         std::vector<std::string>& explanations) {
    const convert::AtomicSelection selection = convert::SelectAtomics(model);
    const bool damageable = (definition.flags & convert::kIdeFlagDamageable) != 0;
    const std::pair<int, const char*> atomics[] = {{selection.main, "atomic"},
                                                   {damageable ? selection.damaged : -1,
                                                    "damaged"}};
    for (const auto& [index, name] : atomics) {
        if (index < 0) {
            continue;
        }
        const convert::SourceAtomic& atomic = model.atomics[static_cast<size_t>(index)];
        const convert::SourceGeometry& source =
            model.geometries[static_cast<size_t>(atomic.geometry)];
        FrameState frame;
        frame.name = name;
        frame.geometry = static_cast<int>(state.model.geometries.size());
        state.model.frames.push_back(frame);
        state.model.geometries.push_back(DescribeGeometry(source, atomic, textures));
        NoteExtraUvSets(source, name, explanations);
        if (source.breakable.present) {
            DescribeBreakable(name, source.breakable, textures, state.breakables);
            fragments.push_back(FragmentMaterials(source.breakable, textures));
        }
        DescribeUvAnimations(name, source, state.model.geometries.back(),
                             model.uvAnimationDictionary, state.uvAnimations);
        if (index == selection.main) {
            AddEffects(source, state.effects);
            if ((definition.flags & convert::kIdeFlagTag) != 0 && source.materials.size() > 1) {
                state.tagLayers.push_back(std::string(name) + "/" +
                                          MaterialKey(state.model.geometries.back().materials[1]));
            }
        } else if (!source.effects.empty()) {
            explanations.push_back("2dfx of the damaged atomic: the engine never reads them");
        }
    }
    if (selection.damaged >= 0 && !damageable) {
        explanations.push_back("the damaged atomic of a model without the damageable flag");
    }
}

// The loader names a weapon's root frame after the model (format.md 3.4);
// animated objects and clumps keep their node names, which animations bind to.
std::string RootName(const convert::SourceFrame& frame, const convert::ModelDefinition& definition) {
    return definition.kind == convert::ObjectKind::Weapon ? definition.name : frame.name;
}

void DescribeClumpModel(const convert::SourceModel& model,
                        const convert::ModelDefinition& definition,
                        const convert::TextureDictionary& textures, ObjectState& state,
                        std::vector<std::string>& explanations) {
    std::vector<int> firstAtomic(model.frames.size(), -1);
    for (size_t a = 0; a < model.atomics.size(); ++a) {
        const size_t frame = static_cast<size_t>(model.atomics[a].frame);
        if (firstAtomic[frame] >= 0) {
            explanations.push_back("frame " + model.frames[frame].name +
                                   ": a second atomic on one frame is not converted");
        }
        firstAtomic[frame] = firstAtomic[frame] < 0 ? static_cast<int>(a) : firstAtomic[frame];
    }
    for (size_t f = 0; f < model.frames.size(); ++f) {
        const convert::SourceFrame& source = model.frames[f];
        FrameState frame;
        const bool root = source.parent < 0;
        frame.name = root ? RootName(model.frames[f], definition) : source.name;
        frame.parent =
            root ? std::string()
                 : (model.frames[static_cast<size_t>(source.parent)].parent < 0
                        ? RootName(model.frames[static_cast<size_t>(source.parent)], definition)
                        : model.frames[static_cast<size_t>(source.parent)].name);
        if (root && !SameName(source.name, frame.name)) {
            explanations.push_back("vanilla root frame " + source.name +
                                   " is named after the model (format.md 3.4)");
        }
        if (!root) {
            frame.local = convert::FromRwFrame(source.matrix);
        }
        const int atomic = firstAtomic[f];
        if (atomic >= 0) {
            const convert::SourceAtomic& owner = model.atomics[static_cast<size_t>(atomic)];
            const convert::SourceGeometry& geometry =
                model.geometries[static_cast<size_t>(owner.geometry)];
            frame.geometry = static_cast<int>(state.model.geometries.size());
            state.model.geometries.push_back(DescribeGeometry(geometry, owner, textures));
            NoteExtraUvSets(geometry, frame.name, explanations);
            DescribeUvAnimations(frame.name, geometry, state.model.geometries.back(),
                                 model.uvAnimationDictionary, state.uvAnimations);
            if (geometry.breakable.present) {
                explanations.push_back("breakable data of a clump model: not converted");
            }
        }
        state.model.frames.push_back(frame);
    }
    for (size_t a = model.atomics.size(); a-- > 0;) {
        const convert::SourceGeometry& geometry =
            model.geometries[static_cast<size_t>(model.atomics[a].geometry)];
        if (!geometry.effects.empty()) {
            AddEffects(geometry, state.effects);
            break;
        }
    }
}

}

std::string BreakableTriangleKey(const std::string& owner,
                                 const std::array<std::array<float, 3>, 3>& positions,
                                 const std::array<std::array<float, 2>, 3>& texCoords,
                                 const std::array<std::array<uint8_t, 4>, 3>& colours,
                                 const std::string& texture, const std::array<uint8_t, 3>& colour) {
    std::string line = owner + " " + ToLowerAscii(texture) + " " + std::to_string(colour[0]) +
                       "," + std::to_string(colour[1]) + "," + std::to_string(colour[2]);
    for (size_t c = 0; c < 3; ++c) {
        line += " (" + ExactNumber(positions[c][0]) + " " + ExactNumber(positions[c][1]) + " " +
                ExactNumber(positions[c][2]) + " " + ExactNumber(texCoords[c][0]) + " " +
                ExactNumber(texCoords[c][1]);
        for (uint8_t channel : colours[c]) {
            line += " " + std::to_string(channel);
        }
        line += ")";
    }
    return line;
}

void BuildObjectReference(const convert::SourceModel& model,
                          const convert::ModelDefinition& definition,
                          const formats::ColModel* collision,
                          const convert::TextureDictionary& textures, ObjectState& state,
                          std::vector<std::string>& explanations) {
    std::vector<GeometryState> fragments;
    if (definition.kind == convert::ObjectKind::Object ||
        definition.kind == convert::ObjectKind::TimedObject) {
        DescribeAtomicModel(model, definition, textures, state, fragments, explanations);
    } else {
        DescribeClumpModel(model, definition, textures, state, explanations);
    }
    std::vector<GeometryState> all = state.model.geometries;
    all.insert(all.end(), fragments.begin(), fragments.end());
    DescribeTextures(all, textures, state.model.textures);
    if (collision != nullptr) {
        DescribeCollision(*collision, state.model.collision);
    }
}

}
