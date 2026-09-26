#include "registry/content_scan.h"

#include "core/log.h"
#include "core/module.h"
#include "registry/id_table.h"
#include "vfs/index_cache.h"
#include "vfs/layers.h"

#include <windows.h>

#include <atomic>
#include <map>
#include <memory>
#include <vector>

namespace registry {
namespace {

std::atomic<const Content*> g_content = nullptr;
std::atomic<uint32_t> g_servedTypes = 0;

HANDLE ReadyEvent() {
    static const HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return event;
}

void LogSummary(const Content& content, const vfs::IndexCache& cache, DWORD elapsed) {
    for (const vfs::Layer& layer : content.files.Layers()) {
        core::Log("layer %s: %s", layer.name.c_str(), core::Narrow(layer.root).c_str());
    }
    std::map<std::string, size_t> counts;
    size_t newIds = 0;
    for (const Asset& asset : content.assets.Assets()) {
        ++counts[TypeName(asset.type)];
        newIds += asset.newId ? 1 : 0;
    }
    for (const auto& [type, count] : counts) {
        core::Log("registry: %u %s assets", static_cast<unsigned>(count), type.c_str());
    }
    core::Log("registry: %u assets with new IDs; index cache %u hits, %u misses; %lu ms",
              static_cast<unsigned>(newIds), static_cast<unsigned>(cache.Hits()),
              static_cast<unsigned>(cache.Misses()), elapsed);
}

}  // namespace

void ScanContent(const std::wstring& gameDirectory) {
    const DWORD start = GetTickCount();
    auto content = std::make_unique<Content>();
    content->gameDirectory = gameDirectory;
    content->cacheDirectory = gameDirectory + L"\\cache";

    std::vector<std::string> notes;
    const std::vector<vfs::Layer> layers =
        vfs::DiscoverLayers(gameDirectory, content->cacheDirectory, notes);
    content->files.Build(layers, notes);

    vfs::IndexCache cache;
    const std::wstring cachePath = content->cacheDirectory + L"\\index.bin";
    cache.Load(cachePath);
    IdTable ids;
    const std::wstring idsPath = gameDirectory + L"\\mods\\ids.json";
    const bool idsUsable = ids.Load(idsPath, notes);
    content->assets.Build(content->files, cache, ids, notes);
    if (!cache.Save(cachePath)) {
        notes.push_back("warning: cannot write cache\\index.bin");
    }
    if (idsUsable && !ids.Save(idsPath)) {
        notes.push_back("error: cannot write mods\\ids.json; new model IDs are not kept");
    }

    for (const std::string& note : notes) {
        core::Log("vfs: %s", note.c_str());
    }
    LogSummary(*content, cache, GetTickCount() - start);
    g_content = content.release();
    SetEvent(ReadyEvent());
}

const Content* WaitForContent(uint32_t timeoutMilliseconds) {
    if (const Content* content = g_content.load()) {
        return content;
    }
    if (WaitForSingleObject(ReadyEvent(), timeoutMilliseconds) != WAIT_OBJECT_0) {
        return nullptr;
    }
    return g_content.load();
}

const Content* ReadyContent() {
    return g_content.load();
}

void SetServed(AssetType type) {
    g_servedTypes |= 1u << static_cast<uint32_t>(type);
}

bool IsServed(AssetType type) {
    return (g_servedTypes.load() & (1u << static_cast<uint32_t>(type))) != 0;
}

const Asset* ServedAsset(int32_t modelId) {
    const Content* content = g_content.load();
    const Asset* asset = content ? content->assets.FindById(modelId) : nullptr;
    return asset && IsServed(asset->type) ? asset : nullptr;
}

}  // namespace registry
