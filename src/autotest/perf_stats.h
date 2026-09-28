#pragma once

#include <cstdint>
#include <vector>

// Measurements of the performance test (perf_test.h): streamed conversions
// by resource kind, reads of the virtual image and frame times, each logged
// as "perf:" lines.
namespace autotest {

// Sorts the texture dictionary slots by the models that use them and starts
// receiving the conversion and read timings; call once in game.
void StartLoadTiming();

// Only loads while recording is on are kept.
void SetLoadRecording(bool recording);

// Logs count, median, p95, max and total milliseconds per resource kind and
// the slowest loads, then forgets the samples.
void LogLoadSummary(const char* phase);

class FrameStats {
public:
    void Add(double milliseconds);
    // Logs frame count, mean frame time and rate, percentiles, frames over
    // 16.7 and 33.3 ms, then forgets the frames.
    void Log(const char* phase);

private:
    std::vector<double> milliseconds_;
};

}  // namespace autotest
