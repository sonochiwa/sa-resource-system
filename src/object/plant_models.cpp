#include "object/plant_models.h"

#include "core/call_redirect.h"
#include "core/log.h"
#include "core/module.h"
#include "game/plant_addresses.h"
#include "game/rw_api.h"
#include "game/rw_types.h"
#include "model/clump_builder.h"
#include "model/geometry_builder.h"
#include "model/gltf_document.h"
#include "model/record_clump.h"
#include "model/transform.h"
#include "object/object_geometry.h"
#include "object/object_tree.h"
#include "ui/texture_sets.h"

#include <cstdint>
#include <string>
#include <vector>

namespace object {
namespace {

using StreamOpenFunction = game::RwStream*(__cdecl*)(int32_t, int32_t, const void*);
using ClumpReadFunction = game::RpClump*(__cdecl*)(game::RwStream*);

constexpr char kPlantFolder[] = "plants/";
// The version the game's own DFF files carry (RW 3.6.0.3, build 0xFFFF).
constexpr uint32_t kLibraryStamp = 0x1803FFFF;

StreamOpenFunction g_streamOpen = nullptr;
ClumpReadFunction g_clumpRead = nullptr;

// The stand-in stream: a clump chunk header for RwStreamFindChunk.
const uint32_t kClumpHeader[3] = {game::kChunkClump, 0, kLibraryStamp};
game::RwMemory g_header = {reinterpret_cast<const uint8_t*>(kClumpHeader), sizeof(kClumpHeader)};
game::RwStream* g_standIn = nullptr;
game::RpClump* g_built = nullptr;

// "models\grass\grass0_1.dff" -> "grass0_1".
std::string FileStem(const char* path) {
    std::string name(path);
    name.erase(0, name.find_last_of("\\/") + 1);
    return name.substr(0, name.rfind('.'));
}

game::RpClump* WrapGeometry(game::RpGeometry* geometry, const std::string& name, bool matFx) {
    return model::CreateClump({{name, -1, model::Identity()}}, {{0, geometry, matFx}});
}

game::RpClump* BuildFromGlb(const std::wstring& path, const std::string& name,
                            std::string& error) {
    model::GltfDocument document;
    ObjectTree tree;
    if (!document.Load(path, error) ||
        !BuildObjectTree(document, ModelKind::kAtomic, name, tree, error)) {
        return nullptr;
    }
    std::vector<MeshNode> meshes;
    for (const MeshNode& mesh : tree.meshes) {
        if (mesh.owner == 0) {
            meshes.push_back(mesh);
        }
    }
    if (meshes.empty()) {
        error = "no mesh";
        return nullptr;
    }
    model::ClumpRecord record;
    record.frames = {{name, -1, model::Identity()}};
    record.atomics.emplace_back();
    if (!PlanObjectGeometry(document, meshes, model::Identity(), {}, {}, record.atomics[0],
                            error)) {
        return nullptr;
    }
    game::RpClump* clump = model::CreateClumpFromRecord(record, error);
    if (!clump && error.empty()) {
        error = "the clump could not be created";
    }
    return clump;
}

// One invisible triangle, so the loader's post-processing has an atomic to
// work on and the game runs without that grass model.
game::RpClump* Placeholder(const std::string& name) {
    model::MeshData mesh;
    mesh.positions.assign(3, model::Vec3{0.0f, 0.0f, 0.0f});
    mesh.uv0.assign(6, 0.0f);
    mesh.triangles.push_back({{0, 1, 2}, 0});
    mesh.materials.push_back(nullptr);
    mesh.normalsWanted = false;
    std::string error;
    game::RpGeometry* geometry = model::CreateGeometry(mesh, {model::MaterialSpec{}}, error);
    return geometry ? WrapGeometry(geometry, name, false) : nullptr;
}

// The redirected call only ever opens a grass file for reading.
game::RwStream* __cdecl StreamOpenHook(int32_t, int32_t, const void* data) {
    const std::string name = FileStem(static_cast<const char*>(data));
    const std::string logical = kPlantFolder + name + ".glb";
    game::RpClump* clump = nullptr;
    // A glb that fails hands over to the next lower layer's.
    for (const std::wstring& path : ui::FindEarlyFiles(logical)) {
        std::string error;
        clump = BuildFromGlb(path, name, error);
        if (clump) {
            core::Log("plants: %s built from %s", name.c_str(), core::Narrow(path).c_str());
            break;
        }
        core::Log("plants: %s: %s", core::Narrow(path).c_str(), error.c_str());
    }
    if (!clump) {
        core::Log("plants: no layer has a usable %s; the grass model is left empty",
                  logical.c_str());
        clump = Placeholder(name);
    }
    if (!clump) {
        return nullptr;
    }
    g_built = clump;
    g_standIn = game::RwStreamOpen(game::kStreamMemory, game::kStreamRead, &g_header);
    return g_standIn;
}

game::RpClump* __cdecl ClumpReadHook(game::RwStream* stream) {
    if (stream != nullptr && stream == g_standIn) {
        game::RpClump* clump = g_built;
        g_built = nullptr;
        g_standIn = nullptr;
        return clump;
    }
    return g_clumpRead(stream);
}

}  // namespace

bool RedirectPlantModels() {
    if (!core::CallSiteUsable(game::kPlantStreamOpen) ||
        !core::CallSiteUsable(game::kPlantClumpRead)) {
        core::Log("plants: the grass models load from models\\grass");
        return false;
    }
    // The read goes first, so an open answered by the stand-in always meets
    // its reader.
    return core::RedirectCall(game::kPlantClumpRead, reinterpret_cast<void*>(&ClumpReadHook),
                              reinterpret_cast<void**>(&g_clumpRead)) &&
           core::RedirectCall(game::kPlantStreamOpen, reinterpret_cast<void*>(&StreamOpenHook),
                              reinterpret_cast<void**>(&g_streamOpen));
}

}  // namespace object
