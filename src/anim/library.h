#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// An animation library read from its glb (format.md section 9), with the
// converter's rules undone: key values in the engine's bone axes, key times
// in seconds as the IFP stores them.
namespace anim {

struct Key {
    float time = 0.0f;
    // x, y, z, w.
    float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float translation[3] = {0.0f, 0.0f, 0.0f};
};

// The keys of one bone. A sequence binds by bone tag when it has one, else by
// its name.
struct Sequence {
    std::string name;
    int32_t boneTag = -1;
    bool translation = false;
    std::vector<Key> keys;
};

struct Clip {
    std::string name;
    // extras.gtasa.compressed: false keeps the clip in floats.
    bool uncompressed = false;
    std::vector<Sequence> sequences;
};

struct Library {
    std::string name;
    std::vector<Clip> clips;
    // Channels the engine has no use for: scale and morph weights.
    size_t ignoredChannels = 0;
};

// Reads a library from the bytes of its glb. False with a reason when the
// file is not a glb, fails glTF validation or breaks a rule of section 9.
bool ReadLibrary(const uint8_t* bytes, size_t size, Library& library, std::string& error);

}  // namespace anim
