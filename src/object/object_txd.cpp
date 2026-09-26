#include "object/object_txd.h"

#include "core/log.h"
#include "core/module.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "model/gltf_document.h"
#include "texture/txd_builder.h"
#include "vfs/object_index.h"

#include <memory>
#include <string>

namespace object {
namespace {

constexpr int32_t kModelIdCount = 20000;

std::vector<std::vector<int32_t>> g_modelsByTxd;

void IndexModels() {
    g_modelsByTxd.assign(static_cast<size_t>(game::TxdSlotCount()), {});
    for (int32_t id = 0; id < kModelIdCount; ++id) {
        void* modelInfo = game::ModelInfo(id);
        const int32_t txd = modelInfo ? game::ModelTxdIndex(modelInfo) : -1;
        if (txd >= 0 && static_cast<size_t>(txd) < g_modelsByTxd.size()) {
            g_modelsByTxd[static_cast<size_t>(txd)].push_back(id);
        }
    }
}

bool AllAssets(int32_t txd) {
    for (const int32_t id : g_modelsByTxd[static_cast<size_t>(txd)]) {
        if (!vfs::FindObject(id)) {
            return false;
        }
    }
    return true;
}

bool Eligible(int32_t txd) {
    if (txd < 0 || static_cast<size_t>(txd) >= g_modelsByTxd.size() ||
        g_modelsByTxd[static_cast<size_t>(txd)].empty() || !AllAssets(txd)) {
        return false;
    }
    for (size_t child = 0; child < g_modelsByTxd.size(); ++child) {
        const int32_t slot = static_cast<int32_t>(child);
        if (game::TxdParentSlot(slot) == txd && !AllAssets(slot)) {
            core::Log("TXD %d: child dictionary %d has models without assets", txd, slot);
            return false;
        }
    }
    return true;
}

}  // namespace

std::vector<uint8_t> BuildObjectTxd(int32_t txdIndex) {
    if (g_modelsByTxd.empty()) {
        IndexModels();
    }
    if (!Eligible(txdIndex)) {
        return {};
    }
    const std::wstring contentRoot = core::GameDirectory() + L"\\content";
    std::vector<std::unique_ptr<model::GltfDocument>> documents;
    std::vector<texture::DictionaryPart> parts;
    for (const int32_t id : g_modelsByTxd[static_cast<size_t>(txdIndex)]) {
        const vfs::ObjectAsset& asset = *vfs::FindObject(id);
        auto document = std::make_unique<model::GltfDocument>();
        std::string error;
        if (!document->Load(asset.glbPath, error)) {
            core::Log("%s: %s; its textures are left out", asset.modelName.c_str(),
                      error.c_str());
            continue;
        }
        texture::DictionarySource source;
        source.glbDirectory = asset.directory;
        source.contentRoot = contentRoot;
        source.providedElsewhere = [](const std::string&) { return false; };
        parts.push_back({document.get(), std::move(source)});
        documents.push_back(std::move(document));
    }
    core::Log("TXD %d: %u models", txdIndex,
              static_cast<unsigned>(g_modelsByTxd[static_cast<size_t>(txdIndex)].size()));
    return texture::BuildSharedDictionary(parts);
}

}  // namespace object
