#pragma once

#include "registry/content_scan.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Animation blocks whose streaming resource reads a library glb from the
// virtual file system instead of an IFP from the IMG archives.
namespace anim {

struct BoundBlock {
    int32_t index = -1;
    std::string name;
    // The copy of the library the block reads (0 is the current copy, then
    // the lower layers'), past the copies that failed in an earlier start.
    size_t copy = 0;
    std::wstring glbPath;
    // The IMG binding the block had, kept for the fallback to the IFP:
    // ms_files slot, offset and size in sectors; no sectors for a new block.
    uint8_t image = 0;
    uint32_t offset = 0;
    uint32_t sectors = 0;
};

// Binds every served library that is neither preloaded nor a cutscene to
// the block of its name, registering a block for a new name. Runs after the
// IMG directories are read. Returns the number of blocks bound.
size_t BindAnimationBlocks(const registry::Content& content);

// The bound block with this index, or nullptr.
const BoundBlock* FindBoundBlock(int32_t index);

// A served library of the active content with this block name, or nullptr.
const registry::Asset* FindServedLibrary(const char* name);

// Reads the block's IFP from its IMG archive. False for a new block.
bool ReadArchivedIfp(const BoundBlock& block, std::vector<uint8_t>& bytes);

// The index of the block with this name (case-insensitive), or -1.
int32_t FindBlockIndex(const char* name);

}  // namespace anim
