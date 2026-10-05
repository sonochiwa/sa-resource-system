#include "streaming/convert_hook.h"

#include "core/pattern_hook.h"
#include "game/anim_addresses.h"
#include "native/native_store.h"

#include <windows.h>

namespace streaming {
namespace {

using ConvertBufferFunction = bool(__cdecl*)(uint8_t*, int32_t);

ConvertBufferFunction g_convertBuffer = nullptr;
ConvertObserver g_observer = nullptr;
bool g_created = false;
int32_t g_convertingId = -1;

bool __cdecl ConvertBufferToObjectHook(uint8_t* buffer, int32_t streamingId) {
    const int32_t previous = g_convertingId;
    g_convertingId = streamingId;
    const ConvertObserver observer = g_observer;
    LARGE_INTEGER start = {};
    if (observer) {
        QueryPerformanceCounter(&start);
    }
    const bool converted = g_convertBuffer(buffer, streamingId);
    if (observer) {
        LARGE_INTEGER end = {};
        QueryPerformanceCounter(&end);
        observer(streamingId, end.QuadPart - start.QuadPart);
    }
    g_convertingId = previous;
    // Native files written meanwhile take over from the next read of their
    // resource; the resource just converted is done with its buffer.
    native::ApplySaved();
    return converted;
}

}  // namespace

bool CreateConvertHook() {
    if (!g_created) {
        g_created = core::CreatePatternHook(game::kConvertBufferToObject,
                                            reinterpret_cast<void*>(&ConvertBufferToObjectHook),
                                            reinterpret_cast<void**>(&g_convertBuffer));
    }
    return g_created;
}

int32_t ConvertingId() {
    return g_convertingId;
}

void SetConvertObserver(ConvertObserver observer) {
    g_observer = observer;
}

}  // namespace streaming
