#pragma once

#include <cstdint>
#include <string>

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

// Adds a file that no streaming resource is bound to yet, for a directory
// entry that binds it later (CStreaming::RequestSpecialModel reads the
// offset and size from the extra-objects directory). Returns its offset, or
// -1 when it is too large or the virtual image is not reserved; sectors gets
// its size in sectors.
int32_t AddFile(const std::wstring& physical, uint64_t size, uint32_t& sectors);

// The file at a CD offset of the virtual image, or nullptr.
const StreamedFile* FileAt(uint32_t offset);

// True when the resource reads from the virtual image.
bool IsBound(int32_t streamingId);

// Number of bound files and the largest one in sectors.
size_t BoundFileCount();
uint32_t LargestSectorCount();

}  // namespace vfs
