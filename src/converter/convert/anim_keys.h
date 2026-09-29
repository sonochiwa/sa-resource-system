#pragma once

#include "converter/formats/ifp.h"

#include <cstddef>
#include <vector>

// Key frames of IFP sequences as glTF channels (format.md 12). Every stored
// key becomes a glTF key. A key time or value the glTF data cannot hold, or
// that the loader would not give back exactly, is written as a valid glTF
// value and its stored value is kept in the sampler's extras.gtasa, where the
// loader takes it from.
namespace convert {

// A key whose stored value the sampler extras keep: its index and value, in
// glTF axes for rotations and translations.
struct StoredKey {
    size_t index = 0;
    float values[4] = {};
};

struct AnimationKeys {
    // The stored time of the first key; the input times count from it.
    float start = 0.0f;
    // Seconds from start, strictly increasing.
    std::vector<float> times;
    // x, y, z, w per key.
    std::vector<float> rotations;
    // x, y, z per key; empty when the sequence has no translation.
    std::vector<float> translations;
    std::vector<StoredKey> storedTimes;
    std::vector<StoredKey> storedRotations;
    std::vector<StoredKey> storedTranslations;
};

// What the conversion kept in extras or left out, summed over the sequences.
struct KeyAdjustments {
    size_t keys = 0;
    // Sequences whose first key is not at time zero; the engine plays them from it.
    size_t shiftedSequences = 0;
    // Times that repeat or step back, which glTF inputs cannot hold, or that
    // start plus input does not give back in floats.
    size_t storedTimes = 0;
    // Rotations off unit length by more than glTF allows, zero, not finite,
    // or in the other hemisphere of the key before.
    size_t storedRotations = 0;
    // Translations that are not finite.
    size_t storedTranslations = 0;
    // ANPK KRTS keys whose scale is not one; the game skips scale on load.
    size_t scaleKeys = 0;
    // Sequences a later one for the same frame replaces (formats::IsSuperseded).
    size_t supersededSequences = 0;
};

AnimationKeys ConvertKeys(const formats::IfpSequence& sequence, bool anpk,
                          KeyAdjustments& adjustments);

}
