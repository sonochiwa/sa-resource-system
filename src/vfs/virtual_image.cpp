#include "vfs/virtual_image.h"

#include "core/log.h"
#include "core/module.h"
#include "game/loader_addresses.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <set>
#include <vector>

namespace vfs {
namespace {

// A name CFileMgr cannot open ('<' is not allowed in Windows file names), so
// the game's own directory pass skips the slot.
constexpr char kImageName[] = "<Resource System VFS>";
constexpr size_t kImageNameSize = 40;

std::vector<StreamedFile> g_files;
std::set<int32_t> g_bound;
uint8_t g_slot = 0;
uint32_t g_fileIndex = 0;
uint32_t g_largest = 0;
bool g_reserved = false;

uint8_t* StreamingInfo(int32_t id) {
    return reinterpret_cast<uint8_t*>(game::kStreamingInfo + id * game::kStreamingInfoSize);
}

uint8_t* StreamingFile(size_t slot) {
    return reinterpret_cast<uint8_t*>(game::kStreamingFiles + slot * game::kStreamingFileSize);
}

template <typename T>
T& At(uint8_t* base, size_t offset) {
    return *reinterpret_cast<T*>(base + offset);
}

}  // namespace

bool ReserveVirtualImage() {
    if (g_reserved) {
        return true;
    }
    size_t slot = game::kStreamingFileCount;
    for (size_t i = game::kStreamingFileCount; i-- > 0;) {
        if (StreamingFile(i)[0] == 0) {
            slot = i;
            break;
        }
    }
    auto* handles = reinterpret_cast<HANDLE*>(game::kStreamFileHandles);
    size_t fileIndex = game::kStreamFileHandleCount;
    for (size_t i = game::kStreamFileHandleCount - 1; i > 0; --i) {
        if (handles[i] == nullptr) {
            fileIndex = i;
            break;
        }
    }
    if (slot == game::kStreamingFileCount || fileIndex == game::kStreamFileHandleCount) {
        core::Log("vfs: no free streaming image slot or CdStream file; the IMG archives stay in "
                  "use");
        return false;
    }
    // A valid handle keeps the table consistent until the first read swaps in
    // a resource file.
    const HANDLE placeholder = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (placeholder == INVALID_HANDLE_VALUE) {
        core::Log("vfs: cannot open NUL (error %lu)", GetLastError());
        return false;
    }
    handles[fileIndex] = placeholder;
    uint8_t* file = StreamingFile(slot);
    std::memset(file, 0, kImageNameSize);
    std::memcpy(file, kImageName, sizeof(kImageName));
    At<bool>(file, game::kStreamingFileNotPlayer) = true;
    At<uint32_t>(file, game::kStreamingFileHandle) =
        static_cast<uint32_t>(fileIndex) << game::kCdStreamFileShift;
    g_slot = static_cast<uint8_t>(slot);
    g_fileIndex = static_cast<uint32_t>(fileIndex);
    g_reserved = true;
    core::Log("vfs: virtual image in streaming slot %u, CdStream file %u",
              static_cast<unsigned>(slot), static_cast<unsigned>(fileIndex));
    return true;
}

uint8_t VirtualImageSlot() {
    return g_slot;
}

uint32_t VirtualFileIndex() {
    return g_fileIndex;
}

uint32_t BindFile(int32_t streamingId, const std::wstring& physical, uint64_t size) {
    if (!g_reserved || streamingId < 0 || streamingId >= game::kStreamingInfoCount ||
        g_bound.count(streamingId) != 0) {
        return 0;
    }
    const uint64_t sectors64 = std::max<uint64_t>(1, (size + game::kSectorSize - 1) /
                                                        game::kSectorSize);
    if (sectors64 > 0xFFFF) {
        core::Log("vfs: %s is too large to stream", core::Narrow(physical).c_str());
        return 0;
    }
    const uint32_t sectors = static_cast<uint32_t>(sectors64);
    uint8_t* info = StreamingInfo(streamingId);
    At<int16_t>(info, game::kInfoNextOnCd) = -1;
    At<uint8_t>(info, game::kInfoImage) = g_slot;
    At<uint32_t>(info, game::kInfoCdPosition) = static_cast<uint32_t>(g_files.size());
    At<uint32_t>(info, game::kInfoCdSize) = sectors;
    g_files.push_back({physical, size, streamingId});
    g_bound.insert(streamingId);
    g_largest = std::max(g_largest, sectors);
    return sectors;
}

uint32_t AddFile(const std::wstring& physical, uint64_t size, uint32_t& sectors) {
    const uint64_t sectors64 = std::max<uint64_t>(1, (size + game::kSectorSize - 1) /
                                                        game::kSectorSize);
    if (!g_reserved || sectors64 > 0xFFFF) {
        return UINT32_MAX;
    }
    sectors = static_cast<uint32_t>(sectors64);
    g_files.push_back({physical, size, -1});
    g_largest = std::max(g_largest, sectors);
    return static_cast<uint32_t>(g_files.size() - 1);
}

const StreamedFile* FileAt(uint32_t offset) {
    return offset < g_files.size() ? &g_files[offset] : nullptr;
}

bool IsBound(int32_t streamingId) {
    return g_bound.count(streamingId) != 0;
}

size_t BoundFileCount() {
    return g_files.size();
}

uint32_t LargestSectorCount() {
    return g_largest;
}

}  // namespace vfs
