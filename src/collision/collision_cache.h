#pragma once

#include "registry/content_scan.h"
#include "vfs/file_index.h"

#include <cstdint>
#include <string>

// Map collision of world objects that come from glb assets (format.md 8).
// Each streamed COL archive of the content is recompiled with the entries of
// served objects taken from their glb collision; the other entries keep
// their bytes. The converter seeds <cache>\collision\<archive>.col with the
// vanilla archive beside a key naming the source archive and the member glbs
// by size, write time and SHA-256, so unchanged content binds the vanilla
// bytes, face groups included. An archive whose members changed is compiled
// into the cook store, named by the source archive and each member's asset
// stamp (cook/asset_stamps.h); an entry compiled from a glb has no face
// groups, which the engine then tests face by face.
namespace collision {

struct ArchiveFile {
    std::wstring path;
    uint64_t size = 0;
};

// World objects get their collision from their glb: objs, tobj and anim
// models (hier clumps and weapons keep the engine's).
bool IsWorldObject(registry::AssetType type);

// The stamp of the collision compiled from the asset's current copy.
uint64_t AssetCollisionStamp(const registry::Content& content, const registry::Asset& asset);

// The file to stream for a collision archive of the content: the seeded
// archive while its key matches, else the compiled archive (compiled now when
// the cook store lacks it), or the source file itself when no served object
// has an entry in it or compiling fails. The answer is kept in the cook
// store with the member asset stamps it depended on, so a later start reads
// neither the archive nor the seed's key while nothing changed.
ArchiveFile ResolveArchive(const registry::Content& content, const vfs::FileEntry& source);

}  // namespace collision
