#pragma once

#include "converter/formats/ifp.h"

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Key-level comparison of a glTF animation channel with an IFP sequence, and
// the tallies an animation library verification prints.
namespace verify {

struct AnimationReport {
    size_t clips = 0;
    size_t channels = 0;
    size_t keys = 0;
    size_t droppedKeys = 0;
    size_t raisedTimes = 0;
    size_t shiftedSequences = 0;
    size_t addedChannels = 0;
    size_t supersededSequences = 0;
    size_t expandedSingleKeys = 0;
    double maxTime = 0.0;
    double maxRaise = 0.0;
    double maxRotation = 0.0;
    double maxVector = 0.0;
    size_t problemCount = 0;
    // Unexplained differences by kind: count and the first examples.
    std::map<std::string, std::pair<size_t, std::vector<std::string>>> problems;

    void Problem(const std::string& kind, const std::string& text);
};

enum class KeyPath {
    Rotation,
    Translation,
    Scale,
};

// A stored key the engine plays, and the time it plays it at.
struct ExpectedKey {
    float time = 0.0f;
    const formats::IfpKeyFrame* frame = nullptr;
};

// Key times and values of a glTF channel, as stored in the glb.
struct ChannelKeys {
    std::vector<float> times;
    std::vector<float> values;
    size_t components = 0;
};

struct ChannelCheck {
    const formats::IfpSequence* sequence = nullptr;
    const std::vector<ExpectedKey>* expected = nullptr;
    bool anpk = false;
    // "<clip>/<node> <path>", for messages.
    std::string label;
};

// The sequence's playable keys at their playback times; counts the dropped,
// shifted and raised ones in the report.
std::vector<ExpectedKey> ExpectedKeys(const formats::IfpSequence& sequence,
                                      AnimationReport& report);

// True when every key holds rest, the node's glTF rest value of the path.
bool IsRestChannel(const ChannelKeys& channel, KeyPath path, const float* rest);

// Compares key times exactly and values within tolerance, reporting differences.
void CompareChannel(const ChannelCheck& check, KeyPath path, const ChannelKeys& channel,
                    AnimationReport& report);

}
