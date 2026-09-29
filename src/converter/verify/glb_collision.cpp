#include "converter/verify/glb_parts.h"

#include "collision/shape_placement.h"
#include "converter/convert/colour_space.h"
#include "converter/convert/surface_names.h"
#include "converter/gltf/glb_reader.h"
#include "converter/verify/loader_effects.h"
#include "converter/verify/reference_state.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <cmath>
#include <variant>

namespace verify {

namespace {

std::array<float, 3> Origin(const convert::Matrix4& toRoot) {
    const convert::Vec3d point = convert::TransformPoint(toRoot, {});
    return {static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z)};
}

model::Mat4 ToMat4(const convert::Matrix4& matrix) {
    model::Mat4 result = {};
    for (size_t i = 0; i < 16; ++i) {
        result.m[i] = static_cast<float>(matrix.m[i]);
    }
    return result;
}

int Lighting(const JsonValue* lighting) {
    if (lighting == nullptr) {
        return 0xFF;
    }
    const int day = static_cast<int>(lighting->NumberOr("day", 15));
    const int night = static_cast<int>(lighting->NumberOr("night", 15));
    return day | night << 4;
}

int Surface(const JsonValue& value, std::vector<std::string>& problems) {
    const std::string name = value.StringOr("surface", "DEFAULT");
    const int index = convert::SurfaceIndex(name);
    if (index < 0) {
        problems.push_back("unknown collision surface " + name);
        return 0;
    }
    return index;
}

void ReadFaces(const cgltf_mesh* mesh, const convert::Matrix4& toRoot,
               std::vector<FaceState>& faces, std::vector<std::string>& problems) {
    for (size_t p = 0; p < mesh->primitives_count; ++p) {
        const cgltf_primitive& primitive = mesh->primitives[p];
        const cgltf_accessor* position = nullptr;
        for (size_t a = 0; a < primitive.attributes_count; ++a) {
            if (primitive.attributes[a].type == cgltf_attribute_type_position) {
                position = primitive.attributes[a].data;
            }
        }
        JsonValue storage;
        const JsonValue* gtasa =
            primitive.material != nullptr ? ReadGtasaExtras(primitive.material->extras, storage)
                                          : nullptr;
        if (position == nullptr || primitive.indices == nullptr || gtasa == nullptr) {
            problems.push_back("collision primitive without POSITION, indices or material");
            continue;
        }
        size_t components = 0;
        const std::vector<float> values = gltf::ReadFloats(position, components);
        const std::vector<uint32_t> indices = gltf::ReadIndices(primitive.indices);
        for (size_t i = 0; i + 2 < indices.size(); i += 3) {
            FaceState face;
            for (size_t c = 0; c < 3; ++c) {
                const float* v = &values[indices[i + c] * 3];
                const std::array<float, 3> gta = convert::GltfToGta(v[0], v[1], v[2]);
                const convert::Vec3d point =
                    convert::TransformPoint(toRoot, {gta[0], gta[1], gta[2]});
                face.corners[c] = {static_cast<float>(point.x), static_cast<float>(point.y),
                                   static_cast<float>(point.z)};
            }
            face.surface = Surface(*gtasa, problems);
            face.lighting = Lighting(gtasa->Find("lighting"));
            faces.push_back(face);
        }
    }
}

std::array<float, 3> ReadVec3(const JsonValue* value) {
    std::array<float, 3> result{};
    for (size_t i = 0; value != nullptr && i < 3 && i < value->items.size(); ++i) {
        result[i] = static_cast<float>(value->items[i].number);
    }
    return result;
}

}

const JsonValue* ReadGtasaExtras(const cgltf_extras& extras, JsonValue& storage) {
    std::string error;
    if (extras.data == nullptr || !ParseJson(extras.data, storage, error) ||
        !storage.IsObject()) {
        return nullptr;
    }
    const JsonValue* gtasa = storage.Find("gtasa");
    return gtasa != nullptr && gtasa->IsObject() ? gtasa : nullptr;
}

void ReadCollisionNode(const cgltf_node* node, const JsonValue& collision,
                       const convert::Matrix4& toRoot, CollisionState& state,
                       std::vector<std::string>& problems) {
    const std::string shape = collision.StringOr("shape", "");
    if (shape == "mesh") {
        if (node->mesh == nullptr) {
            problems.push_back("collision mesh node without a mesh");
            return;
        }
        const bool shadow = collision.StringOr("role", "") == "shadow";
        ReadFaces(node->mesh, toRoot, shadow ? state.shadowFaces : state.faces, problems);
        return;
    }
    ShapeState result;
    result.centre = Origin(toRoot);
    result.surface = Surface(collision, problems);
    result.piece = static_cast<int>(collision.NumberOr("piece", 0));
    result.lighting = Lighting(collision.Find("lighting"));
    result.light = static_cast<int>(collision.NumberOr("light", 0));
    // Placed by the loader's own rule: the node scales the sphere and the box
    // (format.md 11).
    const model::Mat4 world = ToMat4(toRoot);
    if (shape == "sphere") {
        model::Vec3 centre = {};
        ::collision::PlaceSphere(world, static_cast<float>(collision.NumberOr("radius", 0.0)),
                               centre, result.radius);
        state.spheres.push_back(result);
    } else if (shape == "box") {
        // Extents about the origin, so the size is not rounded through the
        // centre's magnitude.
        model::Mat4 linear = world;
        linear.m[12] = linear.m[13] = linear.m[14] = 0.0f;
        const std::array<float, 3> size = ReadVec3(collision.Find("size"));
        model::Vec3 min = {};
        model::Vec3 max = {};
        ::collision::PlaceBox(linear, {size[0], size[1], size[2]}, min, max);
        result.size = {max.x - min.x, max.y - min.y, max.z - min.z};
        state.boxes.push_back(result);
    } else {
        problems.push_back("unknown collision shape " + shape);
    }
}

void ReadCollisionBounds(const JsonValue& root, CollisionState& state) {
    const JsonValue* bounds = root.Find("collisionBounds");
    if (bounds == nullptr) {
        return;
    }
    state.present = true;
    state.boundsMin = ReadVec3(bounds->Find("min"));
    state.boundsMax = ReadVec3(bounds->Find("max"));
    state.sphereCentre = ReadVec3(bounds->Find("center"));
    state.sphereRadius = static_cast<float>(bounds->NumberOr("radius", 0.0));
}

void ReadLightNode(const cgltf_node* node, const convert::Matrix4& toRoot,
                   std::vector<LightState>& lights, std::vector<std::string>& problems) {
    if (node->light == nullptr) {
        problems.push_back("corona node without a KHR_lights_punctual light");
        return;
    }
    formats::Effect2d effect;
    std::string error;
    if (!VehicleLoaderLight(node, Origin(toRoot), effect, error)) {
        problems.push_back(error);
        return;
    }
    lights.push_back(DescribeLight(effect.position, std::get<formats::LightEffect>(effect.data)));
}

}
