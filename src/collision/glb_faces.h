#pragma once

#include "collision/col_entry.h"
#include "core/json.h"
#include "model/gltf_document.h"
#include "model/transform.h"

#include <map>
#include <string>

// The faces of collision mesh nodes (format.md 11).
namespace collision {

// A face mesh being built: corners welded by their stored position.
class FaceMeshBuilder {
public:
    explicit FaceMeshBuilder(FaceMesh& mesh) : mesh_(mesh) {}

    // Appends the triangles of the node's mesh placed by world, in the order
    // the shape's faceOrder gives, else primitive by primitive. Each
    // primitive needs a collision material, whose surface and lighting its
    // faces take (lighting defaults to defaultLighting). False with a reason.
    bool AddNode(const cgltf_node& node, const model::Mat4& world,
                 const core::JsonValue& shape, uint8_t defaultLighting, std::string& error);

private:
    bool Corner(const model::Vec3& point, uint16_t& index, std::string& error);

    FaceMesh& mesh_;
    std::map<std::array<int16_t, 3>, uint16_t> welded_;
};

// The surface index of a surfinfo.dat name ("DEFAULT" when absent) and the
// packed lighting byte of an owner's "surface" and "lighting" keys.
bool ReadSurface(const core::JsonValue& owner, uint8_t defaultLighting, uint8_t& material,
                 uint8_t& lighting, std::string& error);

// extras.gtasa of a glTF extras block, or nullptr.
const core::JsonValue* GtasaOf(const cgltf_extras& extras, core::JsonValue& storage);

}  // namespace collision
