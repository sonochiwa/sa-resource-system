#include "converter/verify/glb_parts.h"

#include "collision/col_entry.h"
#include "collision/glb_collision.h"
#include "converter/gltf/glb_reader.h"
#include "converter/verify/loader_effects.h"
#include "converter/verify/reference_state.h"
#include "model/gltf_document.h"

#pragma warning(push, 3)
#include <cgltf.h>
#pragma warning(pop)

#include <variant>

namespace verify {

namespace {

std::array<float, 3> Origin(const convert::Matrix4& toRoot) {
    const convert::Vec3d point = convert::TransformPoint(toRoot, {});
    return {static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z)};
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

bool CompileGlbCollision(const std::filesystem::path& glbPath, CollisionPath path,
                         CollisionImage& image, std::string& error) {
    model::GltfDocument document;
    collision::Model compiled;
    std::vector<uint8_t> bytes;
    const collision::Rules& rules = path == CollisionPath::kClumpChunk
                                        ? collision::kVehicleRules
                                        : collision::kWorldObjectRules;
    if (!document.Load(glbPath.wstring(), error) ||
        !collision::BuildModel(document, rules, compiled, error) ||
        !collision::WriteCol3("verify", 0, compiled, bytes, error)) {
        return false;
    }
    formats::ColModel parsed;
    size_t size = 0;
    const formats::ParseStatus status =
        formats::ParseColModel({bytes.data(), bytes.size()}, parsed, size);
    if (!status.Ok()) {
        error = "the compiled entry does not parse: " + status.message;
        return false;
    }
    image = DescribeCollision(parsed, path);
    return true;
}

}
