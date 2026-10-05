#pragma once

#include <cstdint>
#include <vector>

// Builds every streamed resource that has no native file yet on a thread of
// its own at the lowest priority, so even the first session after new
// content or a new plugin build soon streams native files only.
namespace native {

// Builds the native file of a streamed resource off the main thread; empty
// when the resource has nothing to build or does not build.
using Builder = std::vector<uint8_t> (*)(int32_t streamingId);

// Starts the thread once, from the main thread; later calls do nothing.
void StartBackgroundBuild(Builder builder);

}  // namespace native
