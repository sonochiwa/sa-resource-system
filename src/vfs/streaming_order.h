#pragma once

#include <cstdint>
#include <string>
#include <vector>

// maps/streaming.json (format.md 2.5): the order in which the game's IMG
// directories registered the streamed files, the texture dictionaries and
// the animation blocks. Saves store resource flags and IPL slots by index,
// and scripts refer to streamed scripts by index, so a game without the
// archives registers them from this list in the same order.
namespace vfs {

struct StreamingOrder {
    // Logical paths of the streamed files (.ipl, .dat, .col, .rrr, .scm).
    std::vector<std::string> resources;
    // Engine names of the IMG texture dictionaries and animation blocks,
    // each once, in directory order.
    std::vector<std::string> textureDictionaries;
    std::vector<std::string> animationBlocks;
};

// Parses the file. False with a reason for anything that is not a
// formatVersion 1 object whose three members, when present, are arrays of
// strings; an absent member is an empty list.
bool ParseStreamingOrder(const std::string& text, StreamingOrder& order, std::string& error);

}  // namespace vfs
