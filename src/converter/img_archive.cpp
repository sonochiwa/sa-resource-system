#include "converter/img_archive.h"

#include "converter/ascii_text.h"
#include "converter/binary.h"
#include "converter/file_io.h"

#include <cstring>

namespace {

constexpr uint64_t kSectorSize = 2048;
constexpr size_t kHeaderSize = 8;
constexpr size_t kDirectoryEntrySize = 32;
constexpr size_t kEntryNameSize = 24;

}

ImgArchive::~ImgArchive() {
    if (file != nullptr) {
        std::fclose(file);
    }
}

bool ImgArchive::Open(const std::filesystem::path& path, std::string& error) {
    const errno_t openResult = _wfopen_s(&file, path.c_str(), L"rb");
    if (openResult != 0 || file == nullptr) {
        file = nullptr;
        error = "cannot open " + PathToUtf8(path);
        return false;
    }
    _fseeki64(file, 0, SEEK_END);
    fileSize = static_cast<uint64_t>(_ftelli64(file));
    _fseeki64(file, 0, SEEK_SET);

    uint8_t header[kHeaderSize];
    if (fileSize < kHeaderSize || std::fread(header, 1, kHeaderSize, file) != kHeaderSize) {
        error = "file is shorter than the IMG header";
        return false;
    }
    if (std::memcmp(header, "VER2", 4) != 0) {
        error = "not an IMG version 2 archive";
        return false;
    }
    return ReadDirectory(ReadValue<uint32_t>(header + 4), error);
}

bool ImgArchive::ReadDirectory(uint32_t count, std::string& error) {
    const uint64_t directoryBytes = static_cast<uint64_t>(count) * kDirectoryEntrySize;
    if (kHeaderSize + directoryBytes > fileSize) {
        error = "directory of " + std::to_string(count) + " entries exceeds the file size";
        return false;
    }
    std::vector<uint8_t> directory(static_cast<size_t>(directoryBytes));
    if (!directory.empty() && std::fread(directory.data(), 1, directory.size(), file) !=
                                  directory.size()) {
        error = "short read in the IMG directory";
        return false;
    }
    entries.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* record = directory.data() + static_cast<size_t>(i) * kDirectoryEntrySize;
        ImgEntry& entry = entries[i];
        entry.offsetSectors = ReadValue<uint32_t>(record);
        // The game reads the streaming size; the archive size is a fallback that
        // only matters for archives written by third-party tools.
        const uint16_t streamingSize = ReadValue<uint16_t>(record + 4);
        const uint16_t archiveSize = ReadValue<uint16_t>(record + 6);
        entry.sizeSectors = streamingSize != 0 ? streamingSize : archiveSize;
        entry.name = ReadFixedString(record + 8, kEntryNameSize);
    }
    return true;
}

bool ImgArchive::ReadEntry(const ImgEntry& entry, std::vector<uint8_t>& bytes,
                           std::string& error) {
    const uint64_t offset = static_cast<uint64_t>(entry.offsetSectors) * kSectorSize;
    const uint64_t size = static_cast<uint64_t>(entry.sizeSectors) * kSectorSize;
    if (offset + size > fileSize) {
        error = "entry " + entry.name + " lies outside the archive";
        return false;
    }
    bytes.resize(static_cast<size_t>(size));
    if (_fseeki64(file, static_cast<long long>(offset), SEEK_SET) != 0) {
        error = "cannot seek to entry " + entry.name;
        return false;
    }
    if (!bytes.empty() && std::fread(bytes.data(), 1, bytes.size(), file) != bytes.size()) {
        error = "short read in entry " + entry.name;
        return false;
    }
    return true;
}
