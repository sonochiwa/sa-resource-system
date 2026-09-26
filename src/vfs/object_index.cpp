#include "vfs/object_index.h"

#include "core/file.h"
#include "core/log.h"
#include "core/module.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "vfs/manifest.h"

#include <map>
#include <memory>

namespace vfs {
namespace {

constexpr int32_t kModelIdCount = 20000;
constexpr size_t kMaxModelNameLength = 23;
constexpr const char* kObjectTypes[] = {"object", "timedObject", "animatedObject", "clump",
                                        "weapon"};

struct Directory {
    std::string name;
    std::wstring path;
};

std::vector<Directory> g_directories;
std::multimap<uint32_t, size_t> g_byKey;
bool g_keysBuilt = false;
// Per model ID: not looked up yet, looked up without an asset, or the asset.
std::vector<int8_t> g_lookedUp;
std::vector<std::unique_ptr<ObjectAsset>> g_assets;

bool IsObjectType(const std::string& type) {
    for (const char* known : kObjectTypes) {
        if (type == known) {
            return true;
        }
    }
    return false;
}

void AddDirectories(const std::wstring& root) {
    for (const std::wstring& name : core::ListSubdirectories(root)) {
        g_directories.push_back({core::Narrow(name), root + L"\\" + name});
    }
}

void BuildKeys() {
    g_keysBuilt = true;
    for (size_t i = 0; i < g_directories.size(); ++i) {
        g_byKey.emplace(game::UppercaseKey(g_directories[i].name.c_str()), i);
    }
}

std::unique_ptr<ObjectAsset> ReadAsset(const Directory& directory, int32_t modelId) {
    Manifest manifest;
    if (directory.name.size() > kMaxModelNameLength ||
        !ReadManifest(directory.path + L"\\asset.json", manifest) ||
        manifest.legacyId != modelId || !IsObjectType(manifest.type)) {
        return nullptr;
    }
    const std::wstring file = manifest.model.empty()
                                  ? std::wstring(directory.path.substr(
                                        directory.path.find_last_of(L'\\') + 1)) + L".glb"
                                  : std::wstring(manifest.model.begin(), manifest.model.end());
    const std::wstring glb = directory.path + L"\\" + file;
    if (file.find_first_of(L"\\/") != std::wstring::npos || !core::FileExists(glb)) {
        core::Log("%s: no glb", directory.name.c_str());
        return nullptr;
    }
    auto asset = std::make_unique<ObjectAsset>();
    asset->legacyId = modelId;
    asset->modelName = directory.name;
    asset->type = manifest.type;
    asset->directory = directory.path;
    asset->glbPath = glb;
    return asset;
}

}  // namespace

void ScanObjectContent(const std::wstring& gameDirectory) {
    const std::wstring base = gameDirectory + L"\\content\\base";
    for (const std::wstring& area : core::ListSubdirectories(base + L"\\objects")) {
        AddDirectories(base + L"\\objects\\" + area);
    }
    AddDirectories(base + L"\\weapons");
    g_lookedUp.assign(kModelIdCount, 0);
    g_assets.resize(kModelIdCount);
    core::Log("content\\base: %u object and weapon asset directories",
              static_cast<unsigned>(g_directories.size()));
}

const ObjectAsset* FindObject(int32_t modelId) {
    if (modelId < 0 || modelId >= kModelIdCount || g_lookedUp.empty()) {
        return nullptr;
    }
    const size_t slot = static_cast<size_t>(modelId);
    if (g_lookedUp[slot] != 0) {
        return g_assets[slot].get();
    }
    g_lookedUp[slot] = 1;
    void* modelInfo = game::ModelInfo(modelId);
    if (!modelInfo) {
        return nullptr;
    }
    if (!g_keysBuilt) {
        BuildKeys();
    }
    const auto range = g_byKey.equal_range(game::ModelKey(modelInfo));
    for (auto it = range.first; it != range.second && !g_assets[slot]; ++it) {
        g_assets[slot] = ReadAsset(g_directories[it->second], modelId);
    }
    return g_assets[slot].get();
}

size_t ObjectDirectoryCount() {
    return g_directories.size();
}

}  // namespace vfs
