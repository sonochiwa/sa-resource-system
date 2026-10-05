#include "object/object_txd.h"

#include "core/log.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "model/gltf_document.h"
#include "object/object_loader.h"
#include "registry/content_scan.h"
#include "texture/txd_builder.h"
#include "vfs/content_index.h"
#include "vfs/virtual_image.h"

#include <memory>
#include <string>

namespace object {
namespace {

constexpr int32_t kModelIdCount = 20000;

// The served object and weapon assets whose models use the dictionary,
// looked up when it loads, since new model infos may join at any time.
std::vector<const registry::Asset*> DictionaryAssets(int32_t txdIndex) {
    std::vector<const registry::Asset*> assets;
    for (int32_t id = 0; id < kModelIdCount; ++id) {
        void* modelInfo = game::ModelInfo(id);
        if (modelInfo && game::ModelTxdIndex(modelInfo) == txdIndex) {
            if (const registry::Asset* asset = ServedObject(id)) {
                assets.push_back(asset);
            }
        }
    }
    return assets;
}

DictionaryMembers LoadAssets(const std::vector<const registry::Asset*>& assets,
                             const std::function<bool(const std::string&)>& providedElsewhere) {
    DictionaryMembers members;
    for (const registry::Asset* asset : assets) {
        auto document = std::make_unique<model::GltfDocument>();
        std::string error;
        if (!document->Load(asset->glbPath, error)) {
            core::Log("%s: %s; its textures are left out", asset->modelName.c_str(),
                      error.c_str());
            continue;
        }
        texture::DictionarySource source;
        source.glbDirectory = asset->directory;
        source.contentRoot = vfs::ContentRoot();
        source.providedElsewhere = providedElsewhere;
        members.parts.push_back({document.get(), std::move(source)});
        members.documents.push_back(std::move(document));
    }
    return members;
}

}  // namespace

std::vector<uint8_t> BuildObjectTxd(int32_t txdIndex) {
    const registry::Content* content = registry::ActiveContent();
    if (!content || !vfs::IsBound(game::kTxdBase + txdIndex)) {
        return {};
    }
    const std::vector<const registry::Asset*> assets = DictionaryAssets(txdIndex);
    if (assets.empty()) {
        return {};
    }
    core::Log("TXD %d: built from %u models", txdIndex, static_cast<unsigned>(assets.size()));
    const DictionaryMembers members =
        LoadAssets(assets, [](const std::string&) { return false; });
    // Without a glb that loads the dictionary does not build, and the slot is
    // not loaded like any other that builds from no copy (format.md 2.2).
    std::vector<uint8_t> file = texture::BuildSharedDictionary(members.parts);
    if (file.empty()) {
        core::Log("TXD %d: no glb of its models loads; not built", txdIndex);
    }
    return file;
}

DictionaryMembers LoadDictionaryMembers(
    int32_t txdIndex, const std::function<bool(const std::string&)>& providedElsewhere) {
    return LoadAssets(DictionaryAssets(txdIndex), providedElsewhere);
}

}  // namespace object
