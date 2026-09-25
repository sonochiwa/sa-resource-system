#include "converter/verify/reference_state.h"

#include "converter/ascii_text.h"
#include "converter/convert/mesh_builder.h"
#include "converter/verify/loader_frames.h"

#include <map>
#include <set>
#include <variant>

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
    material.ambient = source.ambient;
    material.diffuse = source.diffuse;
    material.specular = source.specular;
    for (const formats::MaterialEffectSlot& slot : source.effects.slots) {
        if (source.hasEffects && slot.type == kSlotEnvMap && slot.hasTexture[0]) {
            material.envMap = true;
            material.envTexture = slot.textures[0];
            material.envCoefficient = slot.coefficient;
            material.envFramebufferAlpha = slot.frameBufferAlpha != 0;
        }
    }
    // The format keeps reflection values only inside envMap.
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
                               const convert::SourceAtomic& atomic) {
    GeometryState geometry;
    geometry.normals = (source.format & convert::kGeometryNormals) != 0;
    geometry.lit = (source.format & convert::kGeometryLight) != 0;
    geometry.prelit = (source.format & convert::kGeometryPrelit) != 0;
    geometry.modulate = (source.format & convert::kGeometryModulate) != 0;
    geometry.night = source.night.present;
    geometry.texCoordSets = source.texCoordSets;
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
    for (const convert::SourceMaterial& material : source.materials) {
        geometry.materials.push_back(DescribeMaterial(material));
    }
    return geometry;
}

void DescribeTextures(const std::vector<GeometryState>& geometries,
                      const convert::TextureDictionary& shared,
                      const convert::TextureDictionary& modelTextures,
                      std::vector<TextureState>& textures) {
    std::set<std::string> names;
    std::set<std::string> sampled;
    for (const GeometryState& geometry : geometries) {
        for (const MaterialState& material : geometry.materials) {
            if (!material.texture.empty()) {
                sampled.insert(ToLowerAscii(material.texture));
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
        const convert::TextureImage* image = shared.Find(name);
        image = image != nullptr ? image : modelTextures.Find(name);
        if (image == nullptr) {
            continue;
        }
        textures.push_back(TextureState{image->name, sampled.count(name) != 0,
                                        image->filterAddressing, image->hasAlpha, image->width,
                                        image->height, image->rgba});
    }
}

ShapeState DescribeShape(const formats::ColSurface& surface) {
    ShapeState shape;
    shape.surface = surface.material;
    shape.piece = surface.flag;
    shape.lighting = surface.brightness;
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

void DescribeCollision(const convert::SourceModel& model, CollisionState& collision) {
    const formats::ColModel& col = model.collision;
    collision.present = model.hasCollision;
    if (!collision.present) {
        return;
    }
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

void DescribeLights(const convert::SourceModel& model, std::vector<LightState>& lights) {
    for (const convert::SourceAtomic& atomic : model.atomics) {
        const convert::SourceGeometry& geometry =
            model.geometries[static_cast<size_t>(atomic.geometry)];
        for (const formats::Effect2d& effect : geometry.effects) {
            const auto* light = std::get_if<formats::LightEffect>(&effect.data);
            if (light == nullptr) {
                continue;
            }
            LightState state;
            state.position = ToArray(effect.position);
            state.colour = {light->colour.r, light->colour.g, light->colour.b, light->colour.a};
            state.coronaTexture = light->coronaTexture;
            state.shadowTexture = light->shadowTexture;
            state.distances = {light->coronaFarClip, light->pointLightRange, light->coronaSize,
                               light->shadowSize};
            state.shadowIntensity = light->shadowColourMultiplier;
            state.shadowZDistance = light->shadowZDistance;
            state.flash = light->flashType;
            state.reflection = light->coronaReflection != 0;
            state.flare = light->flareType;
            state.flags = light->flags;
            state.direction = {light->direction[0], light->direction[1], light->direction[2]};
            lights.push_back(state);
        }
    }
}

// Explains every vanilla frame whose name or parent the frame rules change.
void Explain(const convert::SourceModel& model, const LoaderFrames& frames,
             const std::string& modelName, std::vector<std::string>& explanations) {
    std::map<std::string, std::string> parents;
    for (const FrameState& frame : frames.frames) {
        parents[ToLowerAscii(frame.name)] = frame.parent;
    }
    for (size_t i = 0; i < model.frames.size(); ++i) {
        const std::string& vanilla = model.frames[i].name;
        const std::string& loader = frames.nodeFrames[i];
        const int parent = model.frames[i].parent;
        const std::string vanillaParent =
            parent < 0 ? std::string() : model.frames[static_cast<size_t>(parent)].name;
        if (!frames.nodeNotes[i].empty()) {
            explanations.push_back("vanilla frame " + vanilla + ": " + frames.nodeNotes[i]);
        } else if (loader.empty()) {
            explanations.push_back("vanilla frame " + vanilla +
                                   " is a part member without a mesh; it has no frame");
        } else if (!SameName(loader, vanilla) && !(parent < 0 && SameName(loader, modelName))) {
            explanations.push_back("vanilla frame " + vanilla + " becomes " + loader +
                                   " (frame rules: member merge, extra order or role name)");
        } else if (parent >= 0 && !SameName(parents[ToLowerAscii(loader)], vanillaParent)) {
            explanations.push_back("vanilla frame " + vanilla + ": parent " + vanillaParent +
                                   " becomes " + parents[ToLowerAscii(loader)] +
                                   " (frame rules: parent is the nearest ancestor part)");
        }
    }
}

}

void BuildReferenceState(const convert::SourceModel& model,
                         const std::vector<convert::FramePlan>& plans,
                         convert::VehicleClass vehicleClass, const std::string& modelName,
                         const convert::TextureDictionary& shared,
                         const convert::TextureDictionary& modelTextures, ModelState& state,
                         std::vector<std::string>& explanations) {
    const std::vector<int> atomics = convert::FrameAtomics(model);
    std::vector<TreeNode> tree;
    std::vector<GeometryState> geometries;
    for (size_t i = 0; i < model.frames.size(); ++i) {
        TreeNode node;
        node.name = plans[i].nodeName;
        node.part = plans[i].part;
        node.root = plans[i].root;
        node.parent = model.frames[i].parent;
        if (!plans[i].root && !plans[i].collapsed) {
            node.local = convert::FromRwFrame(model.frames[i].matrix);
        }
        if (atomics[i] >= 0) {
            const convert::SourceAtomic& atomic = model.atomics[static_cast<size_t>(atomics[i])];
            node.geometry = static_cast<int>(geometries.size());
            geometries.push_back(DescribeGeometry(
                model.geometries[static_cast<size_t>(atomic.geometry)], atomic));
        }
        tree.push_back(node);
    }
    std::vector<std::string> problems;
    LoaderFrames frames = BuildLoaderFrames(tree, geometries, vehicleClass, modelName, problems);
    for (const std::string& problem : problems) {
        explanations.push_back("vanilla structure: " + problem);
    }
    Explain(model, frames, modelName, explanations);
    state.frames = std::move(frames.frames);
    state.geometries = std::move(frames.geometries);
    DescribeTextures(state.geometries, shared, modelTextures, state.textures);
    DescribeCollision(model, state.collision);
    DescribeLights(model, state.lights);
}

}
