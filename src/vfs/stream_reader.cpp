#include "vfs/stream_reader.h"

#include "core/log.h"
#include "core/module.h"
#include "core/pattern_hook.h"
#include "game/loader_addresses.h"
#include "registry/content_scan.h"
#include "vfs/virtual_image.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <cstring>

namespace vfs {
namespace {

using CdStreamReadFunction = bool(__cdecl*)(int32_t, void*, uint32_t, int32_t);

constexpr int32_t kStreamingChannelCount = 2;

CdStreamReadFunction g_cdStreamRead = nullptr;
std::array<std::atomic<uint32_t>, game::kStreamFileHandleCount> g_reads = {};
std::atomic<uint32_t> g_servedImgReads = 0;
ReadObserver g_readObserver = nullptr;

bool ChannelIdle(int32_t channel) {
    const uint8_t* streams = *reinterpret_cast<uint8_t* const*>(game::kCdStreams);
    const uint8_t* stream = streams + channel * game::kCdStreamSize;
    return *reinterpret_cast<const uint32_t*>(stream + game::kCdStreamSectorsToRead) == 0 &&
           !*reinterpret_cast<const bool*>(stream + game::kCdStreamInUse);
}

// A streaming channel read from an IMG archive: reports every resource of
// the batch that the virtual file system should have provided.
void AuditArchiveRead(int32_t channel) {
    if (channel < 0 || channel >= kStreamingChannelCount) {
        return;
    }
    const auto* models = reinterpret_cast<const int32_t*>(game::kStreamingChannels +
                                                          channel * game::kStreamingChannelSize);
    for (size_t i = 0; i < game::kChannelModelCount && models[i] >= 0; ++i) {
        if (models[i] < game::kTxdBase && registry::ServedAsset(models[i])) {
            ++g_servedImgReads;
            core::Log("vfs: model %d of a served asset was read from an IMG archive", models[i]);
        }
    }
}

bool ReadVirtual(int32_t channel, void* buffer, uint32_t fileIndex, uint32_t offset,
                 int32_t sectors) {
    const HANDLE handle = OpenFileAt(offset);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    // Parsers see whole sectors; the part past the end of the file must be
    // zero (car recordings, collision files). The read fills the rest.
    const size_t length = static_cast<size_t>(sectors) * game::kSectorSize;
    const StreamedFile* file = FileAt(offset);
    const size_t filled = file && file->size < length ? static_cast<size_t>(file->size) : 0;
    if (ChannelIdle(channel)) {
        std::memset(static_cast<uint8_t*>(buffer) + filled, 0, length - filled);
    }
    reinterpret_cast<HANDLE*>(game::kStreamFileHandles)[fileIndex] = handle;
    return g_cdStreamRead(channel, buffer, fileIndex << game::kCdStreamFileShift, sectors);
}

bool __cdecl CdStreamReadHook(int32_t channel, void* buffer, uint32_t position, int32_t sectors) {
    const uint32_t fileIndex = position >> game::kCdStreamFileShift;
    if (fileIndex < game::kStreamFileHandleCount) {
        ++g_reads[fileIndex];
    }
    if (fileIndex != VirtualFileIndex() || VirtualFileIndex() == 0) {
        AuditArchiveRead(channel);
        return g_cdStreamRead(channel, buffer, position, sectors);
    }
    const uint32_t offset = position & ((1u << game::kCdStreamFileShift) - 1);
    const ReadObserver observer = g_readObserver;
    if (!observer) {
        return ReadVirtual(channel, buffer, fileIndex, offset, sectors);
    }
    LARGE_INTEGER start = {};
    LARGE_INTEGER end = {};
    QueryPerformanceCounter(&start);
    const bool queued = ReadVirtual(channel, buffer, fileIndex, offset, sectors);
    QueryPerformanceCounter(&end);
    observer(end.QuadPart - start.QuadPart);
    return queued;
}

}  // namespace

bool CreateReaderHook() {
    return core::CreatePatternHook(game::kCdStreamRead, reinterpret_cast<void*>(&CdStreamReadHook),
                                   reinterpret_cast<void**>(&g_cdStreamRead));
}

void LogReadStatistics() {
    for (size_t i = 0; i < game::kStreamFileHandleCount; ++i) {
        if (g_reads[i] != 0) {
            core::Log("vfs: CdStream file %u: %u reads%s", static_cast<unsigned>(i),
                      g_reads[i].load(), i == VirtualFileIndex() ? " (virtual image)" : "");
        }
    }
    core::Log("vfs: %u reads of served models from IMG archives", g_servedImgReads.load());
}

void SetReadObserver(ReadObserver observer) {
    g_readObserver = observer;
}

}  // namespace vfs
