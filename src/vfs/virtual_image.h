#pragma once

#include "game/rw_types.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// The virtual IMG archive: files of the virtual file system bound to
// streaming resources. A bound resource's CStreamingInfo names the virtual
// image and, as its CD offset, the index of its file here; CdStreamRead
// turns that back into the file.
namespace vfs {

struct StreamedFile {
    std::wstring physical;
    uint64_t size = 0;
    int32_t streamingId = -1;
};

// Claims a free CStreaming::ms_files slot and a free CdStream file index for
// the virtual image. False when either is full; nothing is then bound.
bool ReserveVirtualImage();

// The ms_files slot and the CdStream file index of the virtual image.
uint8_t VirtualImageSlot();
uint32_t VirtualFileIndex();

// Binds a streaming resource to a file: its CStreamingInfo gets the virtual
// image, the file index as offset, the size in sectors and no successor on
// the CD, so every read batch holds one resource. Returns the size in
// sectors, or 0 when the resource could not be bound.
uint32_t BindFile(int32_t streamingId, const std::wstring& physical, uint64_t size);

// Adds a file that no CStreamingInfo names, for a caller that requests it by
// position itself (the clothes builder) or binds it later (a named model's
// extra-objects entry, read by CStreaming::RequestSpecialModel). Returns its
// CD offset, or UINT32_MAX when the virtual image is not reserved or the file
// is too large; sectors gets its size.
uint32_t AddFile(const std::wstring& physical, uint64_t size, uint32_t& sectors);

// The file at a CD offset of the virtual image, or nullptr.
const StreamedFile* FileAt(uint32_t offset);

// True when the resource reads from the virtual image.
bool IsBound(int32_t streamingId);

// Runs a game loader over the IMG archive entry a bound resource had before
// it was bound (the vanilla file of that name), for a resource whose content
// cannot be built. False when it had none (new models), the archive cannot be
// read or the loader fails.
bool LoadArchiveEntry(int32_t streamingId, const std::function<bool(game::RwStream*)>& load);

// Runs a game loader over bytes in memory.
bool LoadFromMemory(std::vector<uint8_t>& bytes,
                    const std::function<bool(game::RwStream*)>& load);

// Number of bound files and the largest one in sectors.
size_t BoundFileCount();
uint32_t LargestSectorCount();

}  // namespace vfs
