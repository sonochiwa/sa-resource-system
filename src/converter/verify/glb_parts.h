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

// boneOfJoint maps the skin's joint indices to the loader's bone indices;
// without it JOINTS_0 and WEIGHTS_0 are not read.
GeometryState ReadGeometry(const cgltf_mesh* mesh, const JsonValue* gtasa,
                           std::vector<std::string>& problems,
                           const std::vector<int>& boneOfJoint = {});

// Textures named by the materials of all geometries: filter, raster, alpha and
// pixels, the raster built as the loader does with an empty texture cache.
void ReadTextures(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                  const std::vector<GeometryState>& geometries,
                  std::vector<TextureState>& textures, std::vector<std::string>& problems);

// The images no material samples, with their settings from the asset data's
// "textures", as the loader adds them to the model's dictionary.
void ReadUnusedTextures(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                        std::vector<TextureState>& textures, std::vector<std::string>& problems);

// The paintjob texture of every KHR_materials_variants variant, in order.
void ReadPaintjobs(const gltf::LoadedGlb& glb, const std::filesystem::path& glbPath,
                   std::vector<TextureState>& paintjobs, std::vector<std::string>& problems);

// A corona or effect node with its transform relative to the model root: the
// 2dfx entry the vehicle loader writes, as EffectKey text.
void ReadEffectNode(const cgltf_node* node, const JsonValue& gtasa, const convert::Matrix4& toRoot,
                    std::vector<std::string>& effects, std::vector<std::string>& problems);

// The image of the collision entry the loader compiles from the glb
// (collision::BuildModel with the world object or vehicle rules, then
// WriteCol3), as the engine keeps it.
bool CompileGlbCollision(const std::filesystem::path& glbPath, CollisionPath path,
                         CollisionImage& image, std::string& error);

// Local transform of a node in GTA axes.
convert::Matrix4 NodeLocalGta(const cgltf_node* node);

}
