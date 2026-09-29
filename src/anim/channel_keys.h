#pragma once

#include "core/json.h"

#include "cgltf.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The keys of one glTF animation sampler and their evaluation between keys.
namespace anim {

struct ChannelKeys {
    // Input times, strictly increasing.
    std::vector<float> times;
    // components values per key, in glTF axes.
    std::vector<float> values;
    size_t components = 0;
    bool step = false;
    // The time the package stores for each key: StoredTime of its input and
    // the sampler's extras.gtasa.start, or its storedTimes entry.
    std::vector<float> storedTimes;
    // Per key: 1 when extras.gtasa.storedValues gives the value the package
    // stores, held in `stored` (components per key, glTF axes).
    std::vector<uint8_t> hasStored;
    std::vector<float> stored;
};

// Reads a sampler's keys and, from its extras.gtasa (nullptr when it has
// none), their stored times and values. A CUBICSPLINE sampler is resampled
// at 60 keys per second into linear keys and may not carry stored keys.
// False when the times do not increase strictly, the output does not match
// the input or the stored keys are malformed.
bool ReadChannel(const cgltf_animation_sampler& sampler, size_t components,
                 const core::JsonValue* gtasa, ChannelKeys& keys, std::string& error);

// The sorted union of the key times of up to two channels.
std::vector<float> MergedTimes(const ChannelKeys* a, const ChannelKeys* b);

// The index of the key at exactly that input time, or -1.
int KeyAt(const ChannelKeys& keys, float time);

// The value at a time: a key's own value at its time, held before the first
// and after the last key, else interpolated (spherical for rotations).
void SampleRotation(const ChannelKeys& keys, float time, float* out);
void SampleVector(const ChannelKeys& keys, float time, float* out);

}  // namespace anim
