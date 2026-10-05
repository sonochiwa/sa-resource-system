#include "native/image_identity.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <vector>

namespace native {
namespace {

constexpr uint64_t kFnvOffset = 14695981039346656037ull;
constexpr uint64_t kFnvPrime = 1099511628211ull;

// A file range, clipped to the file.
struct Range {
    size_t begin = 0;
    size_t end = 0;
};

Range Clip(size_t offset, size_t length, size_t size) {
    const size_t begin = std::min(offset, size);
    return {begin, begin + std::min(length, size - begin)};
}

// The file offset of an RVA inside a section's raw data, or size for none.
size_t FileOffset(const IMAGE_SECTION_HEADER* sections, size_t count, uint32_t rva,
                  size_t size) {
    for (size_t i = 0; i < count; ++i) {
        const IMAGE_SECTION_HEADER& section = sections[i];
        if (rva >= section.VirtualAddress &&
            rva - section.VirtualAddress < section.SizeOfRawData) {
            return std::min<size_t>(section.PointerToRawData + (rva - section.VirtualAddress),
                                    size);
        }
    }
    return size;
}

}  // namespace

uint64_t ImageIdentity(const uint8_t* file, size_t size) {
    if (size < sizeof(IMAGE_DOS_HEADER)) {
        return 0;
    }
    IMAGE_DOS_HEADER dos;
    std::memcpy(&dos, file, sizeof(dos));
    const auto ntOffset = static_cast<size_t>(dos.e_lfanew);
    if (dos.e_magic != IMAGE_DOS_SIGNATURE || ntOffset > size ||
        size - ntOffset < sizeof(IMAGE_NT_HEADERS32)) {
        return 0;
    }
    IMAGE_NT_HEADERS32 nt;
    std::memcpy(&nt, file + ntOffset, sizeof(nt));
    const size_t sectionOffset = ntOffset + offsetof(IMAGE_NT_HEADERS32, OptionalHeader) +
                                 nt.FileHeader.SizeOfOptionalHeader;
    const size_t count = nt.FileHeader.NumberOfSections;
    if (nt.Signature != IMAGE_NT_SIGNATURE || sectionOffset > size ||
        (size - sectionOffset) / sizeof(IMAGE_SECTION_HEADER) < count) {
        return 0;
    }
    std::vector<IMAGE_SECTION_HEADER> sections(count);
    std::memcpy(sections.data(), file + sectionOffset, count * sizeof(IMAGE_SECTION_HEADER));

    std::vector<uint8_t> bytes(file, file + size);
    const IMAGE_DATA_DIRECTORY& debug =
        nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    const size_t debugOffset = FileOffset(sections.data(), count, debug.VirtualAddress, size);
    const Range directory = Clip(debugOffset, debug.Size, size);
    for (size_t entry = directory.begin;
         entry + sizeof(IMAGE_DEBUG_DIRECTORY) <= directory.end;
         entry += sizeof(IMAGE_DEBUG_DIRECTORY)) {
        IMAGE_DEBUG_DIRECTORY record;
        std::memcpy(&record, file + entry, sizeof(record));
        const Range data = Clip(record.PointerToRawData, record.SizeOfData, size);
        std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(data.begin),
                  bytes.begin() + static_cast<std::ptrdiff_t>(data.end), uint8_t{0});
    }
    std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(directory.begin),
              bytes.begin() + static_cast<std::ptrdiff_t>(directory.end), uint8_t{0});

    uint64_t value = kFnvOffset;
    const auto add = [&value](const uint8_t* data, size_t length) {
        for (size_t i = 0; i < length; ++i) {
            value = (value ^ data[i]) * kFnvPrime;
        }
    };
    for (const IMAGE_SECTION_HEADER& section : sections) {
        const Range raw = Clip(section.PointerToRawData, section.SizeOfRawData, size);
        add(section.Name, sizeof(section.Name));
        add(bytes.data() + raw.begin, raw.end - raw.begin);
    }
    return value;
}

}  // namespace native
