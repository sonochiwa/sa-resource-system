#include "object/object_txd.h"

#include "core/log.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "model/gltf_document.h"
#include "object/object_loader.h"
#include "registry/content_scan.h"
#include "texture/native_txd.h"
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

std::vector<uint8_t> BuildFromAssets(const std::vector<const registry::Asset*>& assets) {
    std::vector<std::unique_ptr<model::GltfDocument>> documents;
    std::vector<texture::DictionaryPart> parts;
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
        source.providedElsewhere = [](const std::string&) { return false; };
        parts.push_back({document.get(), std::move(source)});
        documents.push_back(std::move(document));
    }
    // The slot streams from the virtual image, so the IMG dictionary is out of
    // reach; an empty one keeps the models loadable.
    std::vector<uint8_t> file = texture::BuildSharedDictionary(parts);
    return file.empty() ? texture::WriteTxd({}) : file;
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
    return BuildFromAssets(assets);
}

}  // namespace object
