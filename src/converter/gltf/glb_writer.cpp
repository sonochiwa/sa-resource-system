#include "converter/gltf/glb_writer.h"

#include "converter/file_io.h"

#pragma warning(push, 3)
#include <cgltf_write.h>
#pragma warning(pop)

#include <cstdio>
#include <cstring>
#include <deque>

namespace gltf {

namespace {

constexpr uint32_t kGlbMagic = 0x46546C67;
constexpr uint32_t kGlbVersion = 2;
constexpr uint32_t kChunkJson = 0x4E4F534A;
constexpr uint32_t kChunkBinary = 0x004E4942;
constexpr size_t kGlbHeaderSize = 12;
constexpr size_t kChunkHeaderSize = 8;

cgltf_component_type ToCgltf(ComponentType component) {
    switch (component) {
    case ComponentType::UnsignedByte:
        return cgltf_component_type_r_8u;
    case ComponentType::UnsignedShort:
        return cgltf_component_type_r_16u;
    case ComponentType::UnsignedInt:
        return cgltf_component_type_r_32u;
    case ComponentType::Float:
        return cgltf_component_type_r_32f;
    }
    return cgltf_component_type_invalid;
}

cgltf_type ToCgltf(AccessorType type) {
    switch (type) {
    case AccessorType::Scalar:
        return cgltf_type_scalar;
    case AccessorType::Vec2:
        return cgltf_type_vec2;
    case AccessorType::Vec3:
        return cgltf_type_vec3;
    case AccessorType::Vec4:
        return cgltf_type_vec4;
    case AccessorType::Mat4:
        return cgltf_type_mat4;
    }
    return cgltf_type_invalid;
}

cgltf_animation_path_type ToCgltf(AnimationPath path) {
    switch (path) {
    case AnimationPath::Translation:
        return cgltf_animation_path_type_translation;
    case AnimationPath::Scale:
        return cgltf_animation_path_type_scale;
    case AnimationPath::Rotation:
        break;
    }
    return cgltf_animation_path_type_rotation;
}

cgltf_alpha_mode ToCgltf(AlphaMode mode) {
    switch (mode) {
    case AlphaMode::Mask:
        return cgltf_alpha_mode_mask;
    case AlphaMode::Blend:
        return cgltf_alpha_mode_blend;
    case AlphaMode::Opaque:
        break;
    }
    return cgltf_alpha_mode_opaque;
}

// cgltf's writer copies strings into the JSON without escaping, and names
// come from game files, so quotes, backslashes and control bytes are replaced.
std::string SanitizeName(const std::string& name) {
    std::string result = name;
    for (char& c : result) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\' || byte < 0x20 || byte >= 0x7F) {
            c = '_';
        }
    }
    return result;
}

// The cgltf object graph of a Document. cgltf links objects with pointers, so
// every array is sized once and never reallocated after pointers are taken.
class CgltfGraph {
public:
    explicit CgltfGraph(const Document& source) : document(source) {
        FillBuffers();
        FillAccessors();
        FillTextures();
        FillMaterials();
        FillVariants();
        FillMeshes();
        FillLights();
        FillNodes();
        FillSkins();
        FillAnimations();
        FillScene();
    }

    const cgltf_data& Data() const { return data; }

private:
    char* Name(const std::string& name) {
        if (name.empty()) {
            return nullptr;
        }
        strings.push_back(SanitizeName(name));
        return strings.back().data();
    }

    static cgltf_extras Extras(const std::string& json) {
        cgltf_extras extras{};
        extras.data = json.empty() ? nullptr : const_cast<char*>(json.c_str());
        return extras;
    }

    void FillBuffers() {
        buffer.size = document.binary.size();
        data.buffers = &buffer;
        data.buffers_count = document.binary.empty() ? 0 : 1;
        data.bin = document.binary.data();
        data.bin_size = document.binary.size();
        views.resize(document.bufferViews.size());
        for (size_t i = 0; i < views.size(); ++i) {
            views[i].buffer = &buffer;
            views[i].offset = document.bufferViews[i].offset;
            views[i].size = document.bufferViews[i].length;
        }
        data.buffer_views = views.data();
        data.buffer_views_count = views.size();
    }

    void FillAccessors() {
        accessors.resize(document.accessors.size());
        for (size_t i = 0; i < accessors.size(); ++i) {
            const Accessor& source = document.accessors[i];
            cgltf_accessor& target = accessors[i];
            target.component_type = ToCgltf(source.component);
            target.type = ToCgltf(source.type);
            target.normalized = source.normalized;
            target.count = source.count;
            target.buffer_view = &views[static_cast<size_t>(source.bufferView)];
            target.has_min = source.hasBounds;
            target.has_max = source.hasBounds;
            for (size_t c = 0; c < 3; ++c) {
                target.min[c] = source.min[c];
                target.max[c] = source.max[c];
            }
        }
        data.accessors = accessors.data();
        data.accessors_count = accessors.size();
    }

    void FillTextures() {
        images.resize(document.images.size());
        for (size_t i = 0; i < images.size(); ++i) {
            const Image& source = document.images[i];
            images[i].name = Name(source.name);
            if (source.bufferView >= 0) {
                images[i].buffer_view = &views[static_cast<size_t>(source.bufferView)];
                images[i].mime_type = const_cast<char*>("image/png");
            } else {
                images[i].uri = Name(source.uri);
            }
        }
        samplers.resize(document.samplers.size());
        for (size_t i = 0; i < samplers.size(); ++i) {
            const Sampler& source = document.samplers[i];
            samplers[i].mag_filter = static_cast<cgltf_filter_type>(source.magFilter);
            samplers[i].min_filter = static_cast<cgltf_filter_type>(source.minFilter);
            samplers[i].wrap_s = static_cast<cgltf_wrap_mode>(source.wrapS);
            samplers[i].wrap_t = static_cast<cgltf_wrap_mode>(source.wrapT);
        }
        textures.resize(document.textures.size());
        for (size_t i = 0; i < textures.size(); ++i) {
            const Texture& source = document.textures[i];
            textures[i].image = &images[static_cast<size_t>(source.image)];
            textures[i].sampler =
                source.sampler >= 0 ? &samplers[static_cast<size_t>(source.sampler)] : nullptr;
        }
        data.images = images.data();
        data.images_count = images.size();
        data.samplers = samplers.data();
        data.samplers_count = samplers.size();
        data.textures = textures.data();
        data.textures_count = textures.size();
    }

    void FillMaterials() {
        materials.resize(document.materials.size());
        for (size_t i = 0; i < materials.size(); ++i) {
            const Material& source = document.materials[i];
            cgltf_material& target = materials[i];
            target.name = Name(source.name);
            target.has_pbr_metallic_roughness = true;
            cgltf_pbr_metallic_roughness& pbr = target.pbr_metallic_roughness;
            std::memcpy(pbr.base_color_factor, source.baseColor.data(), sizeof(float) * 4);
            pbr.metallic_factor = 0.0f;
            pbr.roughness_factor = 1.0f;
            if (source.baseColorTexture >= 0) {
                pbr.base_color_texture.texture =
                    &textures[static_cast<size_t>(source.baseColorTexture)];
                pbr.base_color_texture.texcoord = source.baseColorTexCoord;
                pbr.base_color_texture.scale = 1.0f;
            }
            if (source.emissiveTexture >= 0) {
                target.emissive_texture.texture =
                    &textures[static_cast<size_t>(source.emissiveTexture)];
                target.emissive_texture.texcoord = source.emissiveTexCoord;
                target.emissive_texture.scale = 1.0f;
                target.emissive_factor[0] = target.emissive_factor[1] = target.emissive_factor[2] =
                    1.0f;
            }
            target.alpha_mode = ToCgltf(source.alphaMode);
            target.alpha_cutoff = 0.5f;
            target.extras = Extras(source.extras);
        }
        data.materials = materials.data();
        data.materials_count = materials.size();
    }

    void FillVariants() {
        variants.resize(document.variants.size());
        for (size_t i = 0; i < variants.size(); ++i) {
            variants[i].name = Name(document.variants[i]);
        }
        data.variants = variants.data();
        data.variants_count = variants.size();
    }

    void FillMeshes() {
        meshes.resize(document.meshes.size());
        size_t primitiveCount = 0;
        size_t attributeCount = 0;
        size_t mappingCount = 0;
        for (const Mesh& mesh : document.meshes) {
            primitiveCount += mesh.primitives.size();
            for (const Primitive& primitive : mesh.primitives) {
                attributeCount += primitive.attributes.size();
                mappingCount += primitive.variants.size();
            }
        }
        primitives.resize(primitiveCount);
        attributes.resize(attributeCount);
        mappings.resize(mappingCount);
        size_t nextMapping = 0;
        size_t nextPrimitive = 0;
        size_t nextAttribute = 0;
        for (size_t m = 0; m < meshes.size(); ++m) {
            const Mesh& source = document.meshes[m];
            meshes[m].name = Name(source.name);
            meshes[m].primitives = primitives.data() + nextPrimitive;
            meshes[m].primitives_count = source.primitives.size();
            meshes[m].extras = Extras(source.extras);
            for (const Primitive& primitive : source.primitives) {
                cgltf_primitive& target = primitives[nextPrimitive++];
                target.type = cgltf_primitive_type_triangles;
                target.indices = &accessors[static_cast<size_t>(primitive.indices)];
                target.material = primitive.material >= 0
                                      ? &materials[static_cast<size_t>(primitive.material)]
                                      : nullptr;
                target.attributes = attributes.data() + nextAttribute;
                target.attributes_count = primitive.attributes.size();
                target.mappings = mappings.data() + nextMapping;
                target.mappings_count = primitive.variants.size();
                for (const VariantMapping& mapping : primitive.variants) {
                    cgltf_material_mapping& out = mappings[nextMapping++];
                    out.variant = static_cast<cgltf_size>(mapping.variant);
                    out.material = &materials[static_cast<size_t>(mapping.material)];
                }
                for (const Attribute& attribute : primitive.attributes) {
                    cgltf_attribute& out = attributes[nextAttribute++];
                    out.name = Name(attribute.name);
                    out.data = &accessors[static_cast<size_t>(attribute.accessor)];
                }
            }
        }
        data.meshes = meshes.data();
        data.meshes_count = meshes.size();
    }

    void FillLights() {
        lights.resize(document.lights.size());
        for (size_t i = 0; i < lights.size(); ++i) {
            const Light& source = document.lights[i];
            lights[i].name = Name(source.name);
            lights[i].type = source.type == LightType::Spot ? cgltf_light_type_spot
                                                            : cgltf_light_type_point;
            std::memcpy(lights[i].color, source.color.data(), sizeof(float) * 3);
            lights[i].intensity = source.intensity;
            lights[i].range = source.range;
            lights[i].spot_inner_cone_angle = source.innerConeAngle;
            lights[i].spot_outer_cone_angle = source.outerConeAngle;
        }
        data.lights = lights.data();
        data.lights_count = lights.size();
    }

    void FillNodes() {
        nodes.resize(document.nodes.size());
        size_t childCount = 0;
        for (const Node& node : document.nodes) {
            childCount += node.children.size();
        }
        children.resize(childCount);
        size_t nextChild = 0;
        for (size_t i = 0; i < nodes.size(); ++i) {
            const Node& source = document.nodes[i];
            cgltf_node& target = nodes[i];
            target.name = Name(source.name);
            target.children = source.children.empty() ? nullptr : children.data() + nextChild;
            target.children_count = source.children.size();
            for (int child : source.children) {
                children[nextChild++] = &nodes[static_cast<size_t>(child)];
            }
            target.mesh = source.mesh >= 0 ? &meshes[static_cast<size_t>(source.mesh)] : nullptr;
            target.light = source.light >= 0 ? &lights[static_cast<size_t>(source.light)] : nullptr;
            FillTransform(source, target);
            target.extras = Extras(source.extras);
        }
        data.nodes = nodes.data();
        data.nodes_count = nodes.size();
    }

    static void FillTransform(const Node& source, cgltf_node& target) {
        if (source.hasMatrix) {
            target.has_matrix = true;
            std::memcpy(target.matrix, source.matrix.data(), sizeof(float) * 16);
            return;
        }
        const auto& t = source.translation;
        const auto& r = source.rotation;
        const auto& s = source.scale;
        target.has_translation = t[0] != 0.0f || t[1] != 0.0f || t[2] != 0.0f;
        target.has_rotation = r[0] != 0.0f || r[1] != 0.0f || r[2] != 0.0f || r[3] != 1.0f;
        target.has_scale = s[0] != 1.0f || s[1] != 1.0f || s[2] != 1.0f;
        std::memcpy(target.translation, t.data(), sizeof(float) * 3);
        std::memcpy(target.rotation, r.data(), sizeof(float) * 4);
        std::memcpy(target.scale, s.data(), sizeof(float) * 3);
    }

    void FillSkins() {
        skins.resize(document.skins.size());
        size_t jointCount = 0;
        for (const Skin& skin : document.skins) {
            jointCount += skin.joints.size();
        }
        joints.resize(jointCount);
        size_t nextJoint = 0;
        for (size_t i = 0; i < skins.size(); ++i) {
            const Skin& source = document.skins[i];
            skins[i].name = Name(source.name);
            skins[i].joints = joints.data() + nextJoint;
            skins[i].joints_count = source.joints.size();
            for (int joint : source.joints) {
                joints[nextJoint++] = &nodes[static_cast<size_t>(joint)];
            }
            skins[i].inverse_bind_matrices =
                source.inverseBindMatrices >= 0
                    ? &accessors[static_cast<size_t>(source.inverseBindMatrices)]
                    : nullptr;
        }
        data.skins = skins.data();
        data.skins_count = skins.size();
    }

    void FillAnimations() {
        animations.resize(document.animations.size());
        size_t samplerCount = 0;
        size_t channelCount = 0;
        for (const Animation& animation : document.animations) {
            samplerCount += animation.samplers.size();
            channelCount += animation.channels.size();
        }
        animationSamplers.resize(samplerCount);
        animationChannels.resize(channelCount);
        size_t nextSampler = 0;
        size_t nextChannel = 0;
        for (size_t i = 0; i < animations.size(); ++i) {
            const Animation& source = document.animations[i];
            cgltf_animation& target = animations[i];
            target.name = Name(source.name);
            target.samplers = animationSamplers.data() + nextSampler;
            target.samplers_count = source.samplers.size();
            for (const AnimationSampler& sampler : source.samplers) {
                cgltf_animation_sampler& out = animationSamplers[nextSampler++];
                out.input = &accessors[static_cast<size_t>(sampler.input)];
                out.output = &accessors[static_cast<size_t>(sampler.output)];
                out.interpolation = cgltf_interpolation_type_linear;
            }
            target.channels = animationChannels.data() + nextChannel;
            target.channels_count = source.channels.size();
            for (const AnimationChannel& channel : source.channels) {
                cgltf_animation_channel& out = animationChannels[nextChannel++];
                out.sampler = target.samplers + channel.sampler;
                out.target_node = &nodes[static_cast<size_t>(channel.node)];
                out.target_path = ToCgltf(channel.path);
            }
        }
        data.animations = animations.data();
        data.animations_count = animations.size();
    }

    void FillScene() {
        for (int node : document.sceneNodes) {
            sceneNodes.push_back(&nodes[static_cast<size_t>(node)]);
        }
        scene.name = Name(document.sceneName);
        scene.nodes = sceneNodes.data();
        scene.nodes_count = sceneNodes.size();
        data.scenes = &scene;
        data.scenes_count = 1;
        data.scene = &scene;
        data.asset.version = const_cast<char*>("2.0");
        data.asset.generator = Name(document.generator);
        data.file_type = cgltf_file_type_glb;
    }

    const Document& document;
    cgltf_data data{};
    cgltf_buffer buffer{};
    cgltf_scene scene{};
    std::vector<cgltf_buffer_view> views;
    std::vector<cgltf_accessor> accessors;
    std::vector<cgltf_image> images;
    std::vector<cgltf_sampler> samplers;
    std::vector<cgltf_texture> textures;
    std::vector<cgltf_material> materials;
    std::vector<cgltf_mesh> meshes;
    std::vector<cgltf_primitive> primitives;
    std::vector<cgltf_attribute> attributes;
    std::vector<cgltf_material_variant> variants;
    std::vector<cgltf_material_mapping> mappings;
    std::vector<cgltf_light> lights;
    std::vector<cgltf_node> nodes;
    std::vector<cgltf_node*> children;
    std::vector<cgltf_node*> sceneNodes;
    std::vector<cgltf_skin> skins;
    std::vector<cgltf_node*> joints;
    std::vector<cgltf_animation> animations;
    std::vector<cgltf_animation_sampler> animationSamplers;
    std::vector<cgltf_animation_channel> animationChannels;
    // Deque elements never move, so the char pointers handed to cgltf stay valid.
    std::deque<std::string> strings;
};

void AppendU32(std::vector<uint8_t>& out, uint32_t value) {
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(value));
}

std::vector<uint8_t> BuildContainer(const std::string& json, const std::vector<uint8_t>& binary) {
    const size_t jsonLength = (json.size() + 3) / 4 * 4;
    const size_t binaryLength = (binary.size() + 3) / 4 * 4;
    size_t total = kGlbHeaderSize + kChunkHeaderSize + jsonLength;
    if (!binary.empty()) {
        total += kChunkHeaderSize + binaryLength;
    }
    std::vector<uint8_t> out;
    out.reserve(total);
    AppendU32(out, kGlbMagic);
    AppendU32(out, kGlbVersion);
    AppendU32(out, static_cast<uint32_t>(total));
    AppendU32(out, static_cast<uint32_t>(jsonLength));
    AppendU32(out, kChunkJson);
    out.insert(out.end(), json.begin(), json.end());
    out.resize(out.size() + jsonLength - json.size(), ' ');
    if (!binary.empty()) {
        AppendU32(out, static_cast<uint32_t>(binaryLength));
        AppendU32(out, kChunkBinary);
        out.insert(out.end(), binary.begin(), binary.end());
        out.resize(out.size() + binaryLength - binary.size(), 0);
    }
    return out;
}

}

bool WriteGlb(const Document& document, const std::filesystem::path& path, std::string& error) {
    const CgltfGraph graph(document);
    cgltf_options options{};
    options.type = cgltf_file_type_glb;
    const cgltf_size size = cgltf_write(&options, nullptr, 0, &graph.Data());
    std::string json(size, '\0');
    const cgltf_size written = cgltf_write(&options, json.data(), json.size(), &graph.Data());
    if (written != size || size == 0) {
        error = "cgltf_write produced " + std::to_string(written) + " of " +
                std::to_string(size) + " bytes";
        return false;
    }
    // cgltf counts the terminating NUL, which is not part of the JSON chunk.
    json.resize(size - 1);
    const std::vector<uint8_t> container = BuildContainer(json, document.binary);
    return WriteFileBytes(path, container.data(), container.size(), error);
}

}
