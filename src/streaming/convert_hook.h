#pragma once

#include <cstdint>

// CStreaming::ConvertBufferToObject turns a streamed resource into its game
// object on the main thread. The hook tells the loaders below it which
// resource they are converting and, for the performance autotest, how long
// each conversion took.
namespace streaming {

// Queues the hook once; later calls only report whether it exists.
bool CreateConvertHook();

// The streaming ID being converted, or -1 outside a conversion.
int32_t ConvertingId();

// Receives the streaming ID and the duration of every conversion, in
// QueryPerformanceCounter ticks. nullptr stops the reports.
using ConvertObserver = void (*)(int32_t streamingId, int64_t ticks);
void SetConvertObserver(ConvertObserver observer);

}  // namespace streaming
