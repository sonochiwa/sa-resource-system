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

// Wait for loose files without activating the registry before LoadLevel.
const Content* WaitForContent();

// Called once when the game starts loading its level: blocks until the scan
// finished and makes the content active for every hook. Only the hooks call
// it, and the initialization thread scans right after installing them, so
// the wait always ends; it is not bounded, because a game that went on
// without the content would silently run the vanilla files instead.
const Content* ActivateContent();

// The active content, or nullptr before activation.
const Content* ActiveContent();

// The content when the scan has finished, active or not. Never blocks.
const Content* ReadyContent();

// Asset types whose models a runtime loader in this build can build.
// Assets of other types stay out of the game, which keeps its IDE lines and
// IMG files for them.
void SetServed(AssetType type);
bool IsServed(AssetType type);

// Models loaded by name (loadedByName peds and clumps) have a runtime loader:
// the extra-objects directory lists their glbs, and the level file drops the
// IMG archive of the cutscene models the content provides.
void SetNamedModelsServed();
bool NamedModelsServed();

// Resolves an image uri of a glb in the virtual file system: the uri, its %XX
// escapes decoded, is taken relative to the glb's logical directory and looked
// up through every layer, so a mod's glb can name base textures by their
// base-relative path. False when the uri leaves the root or no layer provides
// the file.
bool ResolveContentUri(const std::wstring& glbDirectory, const std::string& uri,
                       std::wstring& path);

// A served asset of the active content that owns the model ID, or nullptr.
const Asset* ServedAsset(int32_t modelId);

// A served model whose glb cannot be built moves to the next lower layer's
// copy of its asset (AssetRegistry::UseLowerSource). Runs on the game's
// main thread, where the streamed models are built.
const Asset* UseLowerSource(int32_t modelId);

}  // namespace registry
