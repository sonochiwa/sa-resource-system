#include "autotest/test_object.h"

#include "core/log.h"
#include "core/module.h"
#include "game/render_test_addresses.h"
#include "game/rw_api.h"
#include "model/clump_builder.h"
#include "model/geometry_builder.h"
#include "model/gltf_document.h"
#include "model/mesh_data.h"
#include "registry/content_scan.h"
#include "texture/txd_builder.h"

#include <string>
#include <vector>

namespace autotest {
namespace {

using DictionaryRead = game::RwTexDictionary*(__cdecl*)(game::RwStream*);
using DictionarySet = game::RwTexDictionary*(__cdecl*)(game::RwTexDictionary*);
using DictionaryGet = game::RwTexDictionary*(__cdecl*)();
using AtomicFunction = game::RpAtomic*(__cdecl*)(game::RpAtomic*);
using ClumpUpdate = void(__cdecl*)(game::RpClump*, bool);
using ClumpRender = game::RpClump*(__cdecl*)(game::RpClump*);
using AtomicCallback = game::RpAtomic*(__cdecl*)(game::RpAtomic*, void*);
using ForAllAtomics = game::RpClump*(__cdecl*)(game::RpClump*, AtomicCallback, void*);

game::RpClump* g_clump = nullptr;
bool g_placed = false;

template <typename Function>
Function At(const core::PatternSite& site) {
    return reinterpret_cast<Function>(site.address);
}

game::RwTexDictionary* ReadDictionary(const std::vector<uint8_t>& file) {
    game::RwMemory memory = {file.data(), static_cast<uint32_t>(file.size())};
    game::RwStream* stream = game::RwStreamOpen(game::kStreamMemory, game::kStreamRead, &memory);
    if (!stream) {
        return nullptr;
    }
    game::RwTexDictionary* dictionary = nullptr;
    if (game::RwStreamFindChunk(stream, game::kChunkTexDictionary, nullptr, nullptr)) {
        dictionary = At<DictionaryRead>(game::kTexDictionaryStreamRead)(stream);
    }
    game::RwStreamClose(stream, &memory);
    return dictionary;
}

// One geometry per mesh node, baked into the object's root frame.
bool BuildAtomics(const model::GltfDocument& document, std::vector<model::AtomicSpec>& atomics,
                  std::string& error) {
    const cgltf_data& data = document.data();
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node* node = &data.nodes[i];
        if (!node->mesh) {
            continue;
        }
        model::MeshData mesh;
        if (!model::AppendMesh(document, node->mesh, model::GltfToGta(document.World(node)),
                               mesh, error)) {
            return false;
        }
        model::WeldVertices(mesh);
        std::vector<model::MaterialSpec> materials;
        for (const cgltf_material* material : mesh.materials) {
            materials.push_back(model::DescribeMaterial(document, material));
        }
        game::RpGeometry* geometry = model::CreateGeometry(mesh, materials, error);
        if (!geometry) {
            return false;
        }
        atomics.push_back({0, geometry, false});
    }
    return true;
}

game::RpAtomic* __cdecl SetupAtomic(game::RpAtomic* atomic, void*) {
    At<AtomicFunction>(game::kBuildingAtomicSetupAll)(atomic);
    return atomic;
}

}  // namespace

bool LoadTestObject(const std::wstring& glbPath) {
    model::GltfDocument document;
    std::string error;
    if (!document.Load(glbPath, error)) {
        core::Log("render test: %s: %s", core::Narrow(glbPath).c_str(), error.c_str());
        return false;
    }
    texture::DictionarySource source;
    source.glbDirectory = glbPath.substr(0, glbPath.find_last_of(L'\\'));
    source.contentRoot = source.glbDirectory;
    source.providedElsewhere = [](const std::string&) { return false; };
    game::RwTexDictionary* dictionary = ReadDictionary(texture::BuildDictionary(document, source));
    if (!dictionary) {
        core::Log("render test: the test object's dictionary could not be read");
        return false;
    }
    game::RwTexDictionary* previous = At<DictionaryGet>(game::kTexDictionaryGetCurrent)();
    At<DictionarySet>(game::kTexDictionarySetCurrent)(dictionary);
    std::vector<model::AtomicSpec> atomics;
    const bool built = BuildAtomics(document, atomics, error);
    At<DictionarySet>(game::kTexDictionarySetCurrent)(previous);
    if (!built) {
        for (const model::AtomicSpec& atomic : atomics) {
            game::RpGeometryDestroy(atomic.geometry);
        }
        core::Log("render test: test object: %s", error.c_str());
        return false;
    }
    g_clump = model::CreateClump({{"pbrtestball", -1, model::Identity()}}, atomics);
    if (!g_clump) {
        core::Log("render test: the test object's clump could not be built");
        return false;
    }
    At<ForAllAtomics>(game::kRpClumpForAllAtomics)(g_clump, &SetupAtomic, nullptr);
    core::Log("render test: test object with %u atomics loaded",
              static_cast<unsigned>(atomics.size()));
    return true;
}

void PlaceTestObject(float x, float y, float z) {
    if (!g_clump) {
        return;
    }
    auto* frame = static_cast<game::RwFrame*>(g_clump->object.parent);
    frame->modelling.pos = {x, y, z};
    game::RwFrameUpdateObjects(frame);
    g_placed = true;
}

void RenderTestObject() {
    if (!g_clump || !g_placed) {
        return;
    }
    At<ClumpUpdate>(game::kNightPreRenderUpdate)(g_clump, false);
    At<ClumpRender>(game::kRpClumpRender)(g_clump);
}

}  // namespace autotest
