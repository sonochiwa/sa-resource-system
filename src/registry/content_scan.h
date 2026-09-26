#pragma once

#include "registry/asset.h"
#include "registry/asset_registry.h"
#include "vfs/file_index.h"

#include <cstdint>
#include <string>

// The content the game runs with: the layers, the resolved file index and
// the asset registry, built once per process by the initialization thread
// while the game shows its intro and menu.
namespace registry {

struct Content {
    std::wstring gameDirectory;
    // <game>\cache: disposable (index.bin, zip extractions, level file).
    std::wstring cacheDirectory;
    vfs::FileIndex files;
    AssetRegistry assets;
};

// Builds the content and releases WaitForContent. Runs on the
// initialization thread after the hooks are live.
void ScanContent(const std::wstring& gameDirectory);

// Called once when the game starts loading its level: blocks until the scan
// finished and makes the content active for every hook. nullptr when it did
// not finish within the timeout; the game then loads as if the plugin had no
// content, consistently for the whole session.
const Content* ActivateContent(uint32_t timeoutMilliseconds);

// The active content, or nullptr before activation or after a timeout.
const Content* ActiveContent();

// The content when the scan has finished, active or not. Never blocks.
const Content* ReadyContent();

// Asset types whose models a runtime loader in this build can build.
// Assets of other types stay out of the game, which keeps its IDE lines and
// IMG files for them.
void SetServed(AssetType type);
bool IsServed(AssetType type);

// A served asset of the active content that owns the model ID, or nullptr.
const Asset* ServedAsset(int32_t modelId);

}  // namespace registry
