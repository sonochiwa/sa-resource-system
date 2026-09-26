#include "converter/verify/dff_state.h"

#include "converter/ascii_text.h"
#include "converter/convert/mesh_builder.h"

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
        if (source.hasSkin && i < source.skin.indices.size()) {
            SetSkin(vertex, source.skin.indices[i], source.skin.weights[i]);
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
    // The first material that samples a texture sets its filter.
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
        const convert::TextureImage* image = shared.Find(name);
        image = image != nullptr ? image : modelTextures.Find(name);
        if (image == nullptr) {
            continue;
        }
        const auto filter = sampled.find(name);
        textures.push_back(TextureState{image->name, filter != sampled.end(),
                                        filter != sampled.end() ? filter->second : 0,
                                        image->hasAlpha, image->width, image->height,
                                        image->rgba});
    }
}

}
