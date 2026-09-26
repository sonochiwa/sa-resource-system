#pragma once

#include "converter/convert/transform.h"
#include "converter/json_reader.h"
#include "converter/verify/model_state.h"

#include <filesystem>
#include <string>
#include <vector>

struct cgltf_extras;
struct cgltf_image;
struct cgltf_material;
struct cgltf_mesh;
struct cgltf_node;
struct cgltf_sampler;

namespace gltf {
class LoadedGlb;
}

// Readers for the pieces of a glb that BuildGlbState assembles.
namespace verify {

// Parses extras and returns the "gtasa" member, or nullptr.
const JsonValue* ReadGtasaExtras(const cgltf_extras& extras, JsonValue& storage);

// A name with Blender's ".001" duplicate suffix removed.
std::string StripBlenderSuffix(const std::string& name);

// The RW filter and addressing the loader sets for a texture's sampler.
uint32_t LoaderFilter(const cgltf_sampler* sampler, bool mipmaps);

// Texture name of an image: its name, else the file stem of its URI.
std::string ImageTextureName(const cgltf_image* image);
// Texture name of an extras textureRef (an image name or a relative URI).
std::string TextureRefName(const std::string& reference);

// boneOfJoint maps the skin's joint indices to the loader's bone indices;
// without it JOINTS_0 and WEIGHTS_0 are not read.
GeometryState ReadGeometry(const cgltf_mesh* mesh, const JsonValue* gtasa,
                           std::vector<std::string>& problems,
                           const std::vector<int>& boneOfJoint = {});

// Textures named by the materials of all geometries: filter, raster, alpha and
// pixels, the raster looked up in the texture cache as the loader does.
void ReadTextures(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                  const std::filesystem::path& textureCache,
                  const std::vector<GeometryState>& geometries,
                  std::vector<TextureState>& textures, std::vector<std::string>& problems);

// The loose PNG files next to the glb with their asset.json "textures"
// settings, as the loader adds them to the model's dictionary.
void ReadLooseTextures(const std::filesystem::path& directory,
                       const std::filesystem::path& textureCache,
                       std::vector<TextureState>& textures, std::vector<std::string>& problems);

// The paintjob texture of every KHR_materials_variants variant, in order.
void ReadPaintjobs(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                   const std::filesystem::path& textureCache, std::vector<TextureState>& paintjobs,
                   std::vector<std::string>& problems);

// Collision shapes, collision meshes and lights, with their transforms
// relative to the model root.
void ReadCollisionNode(const cgltf_node* node, const JsonValue& collision,
                       const convert::Matrix4& toRoot, CollisionState& state,
                       std::vector<std::string>& problems);
void ReadLightNode(const cgltf_node* node, const JsonValue& corona,
                   const convert::Matrix4& toRoot, std::vector<LightState>& lights,
                   std::vector<std::string>& problems);
void ReadCollisionBounds(const JsonValue& root, CollisionState& state);

// Local transform of a node in GTA axes.
convert::Matrix4 NodeLocalGta(const cgltf_node* node);

}
