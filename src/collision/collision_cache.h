#pragma once

#include "registry/content_scan.h"
#include "vfs/file_index.h"

#include <cstdint>
#include <string>

// Map collision of world objects that come from glb assets (format.md 8).
// Each streamed COL archive of the content is recompiled with the entries of
// served objects taken from their glb collision; the other entries keep
// their bytes. The result lives in <cache>\collision\<archive>.col beside a
// key naming the source archive and the member glbs by size, write time and
// SHA-256. The converter seeds the cache with the vanilla archives, so
// unchanged content binds the vanilla bytes, face groups included; an entry
// compiled from a glb has no face groups, which the engine then tests face
// by face.
namespace collision {

struct ArchiveFile {
    std::wstring path;
    uint64_t size = 0;
};

// The file to stream for a collision archive of the content: the cached
// archive, compiled now when its key no longer matches, or the source file
// itself when no served object has an entry in it or compiling fails. The
// answer is kept in the cook store with the member glbs it depended on, so
// a later start reads neither the archive nor its key while nothing changed.
ArchiveFile ResolveArchive(const registry::Content& content, const vfs::FileEntry& source);

}  // namespace collision
