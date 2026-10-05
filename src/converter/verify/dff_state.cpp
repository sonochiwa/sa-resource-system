#include "converter/verify/dff_state.h"

#include "converter/ascii_text.h"
#include "converter/convert/material_semantics.h"
#include "converter/convert/mesh_builder.h"
#include "converter/convert/texture_dds.h"

#include <set>

namespace verify {

namespace {

constexpr uint32_t kSlotBumpMap = 1;
constexpr uint32_t kSlotEnvMap = 2;
constexpr uint32_t kSlotDual = 4;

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
        if (source.hasEffects && slot.type == kSlotEnvMap) {
            material.envMap = true;
            material.envTexture = slot.hasTexture[0] ? slot.textures[0] : std::string();
            material.envCoefficient = slot.coefficient;
            material.envFramebufferAlpha = slot.frameBufferAlpha != 0;
        }
    }
    material.reflection = source.hasReflection;
    if (material.reflection) {
        const formats::ReflectionMaterial& r = source.reflection;
        material.reflectionValues = {r.scaleX, r.scaleY, r.offsetX, r.offsetY, r.shininess};
    }
    material.specularMaterial = source.hasSpecularMaterial;
    if (material.specularMaterial) {
        material.specularLevel = source.specularMaterial.level;
        material.specularTexture = source.specularMaterial.texture;
    }
    material.matFx = DffMatFxKey(source);
    const formats::Rgba& c = source.colour;
    const bool lamp = source.textured &&
                      convert::SameTextureName(source.texture, convert::kLightsTexture) &&
                      convert::LightForColour(c.r, c.g, c.b) != nullptr;
    if (convert::PaintSlotForColour(c.r, c.g, c.b) != nullptr || lamp) {
        material.legacyColour = {c.r, c.g, c.b};
    }
    return material;
}

}

std::string DffMatFxKey(const convert::SourceMaterial& source) {
    const formats::MaterialEffectSlot* dual = nullptr;
    const formats::MaterialEffectSlot* bump = nullptr;
    for (const formats::MaterialEffectSlot& slot : source.effects.slots) {
        dual = source.hasEffects && slot.type == kSlotDual ? &slot : dual;
        bump = source.hasEffects && slot.type == kSlotBumpMap ? &slot : bump;
    }
    return MatFxKey(dual != nullptr, dual ? dual->textures[0] : "", dual ? dual->sourceBlend : 0,
                    dual ? dual->destinationBlend : 0, bump != nullptr,
                    bump ? bump->coefficient : 0.0f, bump ? bump->textures[1] : "",
                    bump ? bump->textures[0] : "");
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
        for (size_t set = 0; set < vertex.texCoords.size(); ++set) {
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
    for (const convert::SourceTriangle& triangle : convert::DrawnTriangles(source)) {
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
    for (const GeometryState& geometry : geometries) {
        for (const MaterialState& material : geometry.materials) {
            for (const std::string* name :
                 {&material.texture, &material.envTexture, &material.specularTexture}) {
                if (!name->empty()) {
                    names.insert(ToLowerAscii(*name));
                }
            }
        }
    }
    for (const std::string& name : names) {
        const convert::TextureImage* sharedImage = shared.Find(name);
        const convert::TextureImage* image =
            sharedImage != nullptr ? sharedImage : modelTextures.Find(name);
        if (image != nullptr) {
            textures.push_back(DescribeTexture(*image));
            textures.back().own = sharedImage == nullptr;
        }
    }
}

// The model dictionary's textures that no material resolves to (vehicle.txd
// comes first): the converter embeds them as images no material samples.
void DescribeUnusedTextures(const std::vector<TextureState>& used,
                            const convert::TextureDictionary& modelTextures,
                            std::vector<TextureState>& unused) {
    std::set<std::string> names;
    for (const TextureState& texture : used) {
        if (texture.own) {
            names.insert(ToLowerAscii(texture.name));
        }
    }
    for (const convert::TextureImage& image : modelTextures.textures) {
        if (names.count(ToLowerAscii(image.name)) == 0) {
            unused.push_back(DescribeTexture(image));
        }
    }
}

// The runtime raster of a TXD texture; without a Direct3D native texture
// nothing is known about it.
TextureState DescribeTexture(const convert::TextureImage& image) {
    TextureState texture;
    texture.name = image.name;
    texture.own = true;
    texture.filterAddressing = image.filterAddressing & 0xFFFF;
    texture.rasterFormat = image.hasNative ? image.native.rasterFormat : 0;
    texture.levels = image.hasNative ? image.native.levels.size() : 0;
    texture.alpha = image.hasAlpha;
    texture.width = image.width;
    texture.height = image.height;
    texture.rgba = image.rgba;
    texture::BlockImage blocks;
    if (convert::NativeBlockImage(image, blocks)) {
        texture.blocks = std::move(blocks.levels);
    }
    return texture;
}

}
