#include "object/object_txd.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "game/game_api.h"
#include "game/loader_addresses.h"
#include "model/gltf_document.h"
#include "object/object_loader.h"
#include "registry/content_scan.h"
#include "texture/native_txd.h"
#include "texture/txd_builder.h"
#include "vfs/content_index.h"
#include "vfs/virtual_image.h"

#include <windows.h>

#include <cctype>
#include <memory>
#include <mutex>
#include <string>

namespace object {
namespace {

constexpr int32_t kModelIdCount = 20000;
constexpr wchar_t kCacheFolder[] = L"\\txd\\";
// Shared object textures live below this folder of the content.
constexpr char kTexturesFolder[] = "textures";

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

// FNV-1a over the loose files under textures/ of every layer: the files a
// glb's uri images resolve to. Computed once per session.
uint64_t TexturesStamp(const registry::Content& content) {
    static std::once_flag once;
    static uint64_t stamp = 14695981039346656037ull;
    std::call_once(once, [&content] {
        const auto mix = [](uint64_t value) {
            for (int i = 0; i < 8; ++i) {
                stamp = (stamp ^ (value & 0xFF)) * 1099511628211ull;
                value >>= 8;
            }
        };
        for (const vfs::FileEntry* file : content.files.LooseFilesUnder(kTexturesFolder)) {
            for (const char c : file->path) {
                mix(static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(c))));
            }
            mix(file->size);
            mix(file->writeTime);
            mix(file->layer);
        }
    });
    return stamp;
}

// The cache key of a dictionary: the textures stamp, then each member glb
// by asset path, size and write time.
std::string DictionaryKey(const registry::Content& content,
                          const std::vector<const registry::Asset*>& assets) {
    std::string key = "textures " + std::to_string(TexturesStamp(content)) + "\n";
    for (const registry::Asset* asset : assets) {
        key += asset->key + " " + std::to_string(asset->glbSize) + " " +
               std::to_string(asset->glbWriteTime) + "\n";
    }
    return key;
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
    const std::string name = assets.front()->textureDictionary.empty()
                                 ? std::to_string(txdIndex)
                                 : assets.front()->textureDictionary;
    const std::wstring path = content->cacheDirectory + kCacheFolder + core::Widen(name) + L".txd";
    const std::string key = DictionaryKey(*content, assets);
    std::vector<uint8_t> recorded;
    std::vector<uint8_t> file;
    if (core::FileExists(path + L".key") && core::ReadWholeFile(path + L".key", recorded) &&
        std::string(recorded.begin(), recorded.end()) == key && core::ReadWholeFile(path, file)) {
        return file;
    }
    core::Log("TXD %d (%s): built from %u models", txdIndex, name.c_str(),
              static_cast<unsigned>(assets.size()));
    file = BuildFromAssets(assets);
    if (!core::WriteWholeFile(path, file) ||
        !core::WriteWholeFile(path + L".key", std::vector<uint8_t>(key.begin(), key.end()))) {
        core::Log("TXD %s: the cache cannot be written", name.c_str());
    }
    return file;
}

}  // namespace object
