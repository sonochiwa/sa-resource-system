#pragma once

#include "cgltf.h"

#include <cstddef>
#include <string>
#include <vector>

// The keys of one glTF animation sampler and their evaluation between keys.
namespace anim {

struct ChannelKeys {
    std::vector<float> times;
    // components values per key.
    std::vector<float> values;
    size_t components = 0;
    bool step = false;
};

// Reads a sampler's keys. A CUBICSPLINE sampler is resampled at 60 keys per
// second into linear keys. False when the times do not increase strictly or
// the output does not match the input.
bool ReadChannel(const cgltf_animation_sampler& sampler, size_t components, ChannelKeys& keys,
                 std::string& error);

// The sorted union of the key times of up to two channels.
std::vector<float> MergedTimes(const ChannelKeys* a, const ChannelKeys* b);

// The value at a time: a key's own value at its time, held before the first
// and after the last key, else interpolated (spherical for rotations).
void SampleRotation(const ChannelKeys& keys, float time, float* out);
void SampleVector(const ChannelKeys& keys, float time, float* out);

}  // namespace anim
