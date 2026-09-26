#pragma once

// Logs what the game holds for an animation block right after it loaded:
// each hierarchy (name hash, sequence count, compression, total time) and
// each sequence (bone tag or name hash, flags, key count and a hash of its
// key data), so the dumps of an IFP and a glb load compare line by line.
namespace autotest {

void DumpAnimationBlock(const char* name);

}  // namespace autotest
