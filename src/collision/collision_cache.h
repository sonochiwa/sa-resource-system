#pragma once

#include "registry/content_scan.h"
#include "vfs/file_index.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Map collision of world objects that come from glb assets (format.md 11).
// Each streamed COL archive of the content streams with the entries of
// served world objects compiled from their glb; the other entries keep the
// archive's bytes. A compiled archive is kept in the native store under the
// source archive and the stamps of its members' copies, so it is rebuilt
// from the content alone whenever it is missing.
namespace collision {

struct ArchiveFile {
    std::wstring path;
    uint64_t size = 0;
};

// World objects get their collision from their glb: objs, tobj and anim
// models (hier clumps and weapons keep the engine's).
bool IsWorldObject(registry::AssetType type);

// The stamp of every copy of the asset that its collision may come from.
uint64_t AssetCollisionStamp(const registry::Content& content, const registry::Asset& asset);

// The COL3 entry of a world object under the given name (at most
// kMaxEntryName characters, which SplitArchive and the manifest reader
// ensure) and model ID, compiled from the glb of the asset's current copy,
// else of the first lower layer's copy that compiles (format.md 2.2); a
// model without collision when no copy compiles.
std::vector<uint8_t> CompileEntry(const registry::Asset& asset, const std::string& name,
                                  uint16_t modelId);

class ArchiveResolver {
public:
    explicit ArchiveResolver(const registry::Content& content);

    // The file to stream for a collision archive of the content: the
    // compiled archive (compiled now when the native store lacks it), or the
    // source file itself when no served world object has an entry in it.
    ArchiveFile Resolve(const vfs::FileEntry& source) const;

private:
    const registry::Content& content_;
    // Served world objects with a glb by model name key.
    std::map<std::string, const registry::Asset*> members_;
};

}  // namespace collision
