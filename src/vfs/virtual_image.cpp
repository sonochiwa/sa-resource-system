#include "vfs/virtual_image.h"

#include "core/log.h"
#include "core/module.h"
#include "game/loader_addresses.h"
#include "game/rw_api.h"
#include "vfs/content_index.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>

namespace vfs {
namespace {

// A name CFileMgr cannot open ('<' is not allowed in Windows file names), so
// the game's own directory pass skips the slot.
constexpr char kImageName[] = "<Resource System VFS>";
constexpr size_t kImageNameSize = 40;

// Where a bound resource lay in the IMG archives before it was bound.
struct ArchiveEntry {
    uint8_t image;
    uint32_t position;
    uint32_t sectors;
};

std::vector<StreamedFile> g_files;
std::vector<HANDLE> g_handles;
std::map<int32_t, uint32_t> g_offsetOf;
std::map<int32_t, ArchiveEntry> g_archiveEntries;
// Guards the bindings: the background cooker asks whether a slot is bound.
std::recursive_mutex g_bindings;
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

// CStreamingInfo keeps the size in sectors; larger files are refused.
uint32_t SectorsOf(const std::wstring& physical, uint64_t size) {
    constexpr uint64_t kMaxSectors = 0xFFFF;
    const uint64_t sectors =
        std::max<uint64_t>(1, (size + game::kSectorSize - 1) / game::kSectorSize);
    if (sectors > kMaxSectors) {
        core::Log("vfs: %s is too large to stream", core::Narrow(physical).c_str());
        return 0;
    }
    return static_cast<uint32_t>(sectors);
}

void PointAt(int32_t streamingId, uint32_t offset, uint32_t sectors) {
    uint8_t* info = StreamingInfo(streamingId);
    At<int16_t>(info, game::kInfoNextOnCd) = -1;
    At<uint8_t>(info, game::kInfoImage) = g_slot;
    At<uint32_t>(info, game::kInfoCdPosition) = offset;
    At<uint32_t>(info, game::kInfoCdSize) = sectors;
}

// A read batch follows the successor links on the CD; a resource that moves
// to the virtual image while the game runs must be nobody's successor.
void CutLinksTo(int32_t streamingId) {
    for (int32_t id = 0; id < game::kStreamingInfoCount; ++id) {
        int16_t& next = At<int16_t>(StreamingInfo(id), game::kInfoNextOnCd);
        if (next == streamingId) {
            next = -1;
        }
    }
}

// Reads the archive entry a resource had before it was bound, whole.
bool ReadArchiveEntry(int32_t streamingId, std::vector<uint8_t>& bytes) {
    auto found = g_archiveEntries.find(streamingId);
    if (found == g_archiveEntries.end() || found->second.image >= game::kStreamingFileCount) {
        return false;
    }
    const ArchiveEntry& entry = found->second;
    const auto* name = reinterpret_cast<const char*>(StreamingFile(entry.image));
    const std::wstring path =
        ContentRoot() + L"\\" + core::Widen(std::string(name, strnlen(name, kImageNameSize)));
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        core::Log("vfs: cannot open %s (error %lu)", core::Narrow(path).c_str(), GetLastError());
        return false;
    }
    LARGE_INTEGER offset = {};
    offset.QuadPart = static_cast<LONGLONG>(entry.position) * game::kSectorSize;
    bytes.assign(static_cast<size_t>(entry.sectors) * game::kSectorSize, 0);
    DWORD read = 0;
    const bool ok = SetFilePointerEx(file, offset, nullptr, FILE_BEGIN) &&
                    ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr);
    if (!ok) {
        core::Log("vfs: cannot read %s (error %lu)", core::Narrow(path).c_str(), GetLastError());
    }
    CloseHandle(file);
    return ok;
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
    std::lock_guard<std::recursive_mutex> lock(g_bindings);
    if (!g_reserved || streamingId < 0 || streamingId >= game::kStreamingInfoCount ||
        g_offsetOf.count(streamingId) != 0) {
        return 0;
    }
    const uint32_t sectors = SectorsOf(physical, size);
    if (sectors == 0) {
        return 0;
    }
    uint8_t* info = StreamingInfo(streamingId);
    const uint32_t archiveSectors = At<uint32_t>(info, game::kInfoCdSize);
    if (archiveSectors != 0) {
        g_archiveEntries[streamingId] = {At<uint8_t>(info, game::kInfoImage),
                                         At<uint32_t>(info, game::kInfoCdPosition),
                                         archiveSectors};
    }
    const auto offset = static_cast<uint32_t>(g_files.size());
    PointAt(streamingId, offset, sectors);
    g_files.push_back({physical, size, streamingId});
    g_handles.push_back(INVALID_HANDLE_VALUE);
    g_offsetOf[streamingId] = offset;
    g_largest = std::max(g_largest, sectors);
    return sectors;
}

bool RebindFile(int32_t streamingId, const std::wstring& physical, uint64_t size) {
    std::lock_guard<std::recursive_mutex> lock(g_bindings);
    if (!g_reserved || streamingId < 0 || streamingId >= game::kStreamingInfoCount) {
        return true;
    }
    const uint8_t state = At<uint8_t>(StreamingInfo(streamingId), game::kInfoLoadState);
    if (state == game::kLoadStateReading || state == game::kLoadStateFinishing) {
        return false;
    }
    const uint32_t sectors = SectorsOf(physical, size);
    const uint32_t buffer = *reinterpret_cast<const uint32_t*>(game::kStreamingBufferSize);
    if (sectors == 0 || sectors > buffer) {
        return true;
    }
    const auto found = g_offsetOf.find(streamingId);
    if (found == g_offsetOf.end()) {
        CutLinksTo(streamingId);
        BindFile(streamingId, physical, size);
        return true;
    }
    const uint32_t offset = found->second;
    if (g_handles[offset] != INVALID_HANDLE_VALUE) {
        CloseHandle(g_handles[offset]);
        g_handles[offset] = INVALID_HANDLE_VALUE;
    }
    g_files[offset].physical = physical;
    g_files[offset].size = size;
    PointAt(streamingId, offset, sectors);
    return true;
}

uint32_t AddFile(const std::wstring& physical, uint64_t size, uint32_t& sectors) {
    const uint64_t sectors64 = std::max<uint64_t>(1, (size + game::kSectorSize - 1) /
                                                        game::kSectorSize);
    if (!g_reserved || sectors64 > 0xFFFF) {
        return UINT32_MAX;
    }
    sectors = static_cast<uint32_t>(sectors64);
    g_files.push_back({physical, size, -1});
    g_handles.push_back(INVALID_HANDLE_VALUE);
    g_largest = std::max(g_largest, sectors);
    return static_cast<uint32_t>(g_files.size() - 1);
}

const StreamedFile* FileAt(uint32_t offset) {
    return offset < g_files.size() ? &g_files[offset] : nullptr;
}

HANDLE OpenFileAt(uint32_t offset) {
    if (offset >= g_files.size()) {
        return INVALID_HANDLE_VALUE;
    }
    HANDLE& handle = g_handles[offset];
    if (handle != INVALID_HANDLE_VALUE) {
        return handle;
    }
    // The CdStream thread reads with the flags it opened the IMG archives
    // with. The file stays open for the session; sharing lets tools rewrite
    // content and the cook store replace its files meanwhile.
    const DWORD flags = *reinterpret_cast<const DWORD*>(game::kStreamFileCreateFlags);
    handle = CreateFileW(g_files[offset].physical.c_str(), GENERIC_READ,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_EXISTING, flags | FILE_ATTRIBUTE_READONLY | FILE_FLAG_RANDOM_ACCESS,
                         nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        core::Log("vfs: cannot open %s (error %lu)", core::Narrow(g_files[offset].physical).c_str(),
                  GetLastError());
    }
    return handle;
}

bool IsBound(int32_t streamingId) {
    std::lock_guard<std::recursive_mutex> lock(g_bindings);
    return g_offsetOf.count(streamingId) != 0;
}

bool LoadArchiveEntry(int32_t streamingId, const std::function<bool(game::RwStream*)>& load) {
    std::vector<uint8_t> bytes;
    if (!ReadArchiveEntry(streamingId, bytes)) {
        core::Log("vfs: resource %d: no content copy can be built and it has no archive entry",
                  streamingId);
        return false;
    }
    core::Log("vfs: resource %d: loading its IMG archive entry", streamingId);
    return LoadFromMemory(bytes, load);
}

bool LoadFromMemory(std::vector<uint8_t>& bytes,
                    const std::function<bool(game::RwStream*)>& load) {
    game::RwMemory memory = {bytes.data(), static_cast<uint32_t>(bytes.size())};
    game::RwStream* stream = game::RwStreamOpen(game::kStreamMemory, game::kStreamRead, &memory);
    if (!stream) {
        return false;
    }
    const bool loaded = load(stream);
    game::RwStreamClose(stream, &memory);
    return loaded;
}

size_t BoundFileCount() {
    return g_files.size();
}

uint32_t LargestSectorCount() {
    return g_largest;
}

}  // namespace vfs
