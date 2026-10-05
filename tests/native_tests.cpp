#include "native_tests.h"

#include "native/image_identity.h"
#include "test_support.h"

#include <windows.h>

#include <cstddef>
#include <cstring>
#include <vector>

namespace tests {
namespace {

constexpr size_t kHeadersSize = 0x200;
constexpr size_t kSectionSize = 0x200;
constexpr uint32_t kSectionAlignment = 0x1000;

// A PE file with a code section and a data section that holds a debug
// directory entry and its CodeView record.
std::vector<uint8_t> TestImage() {
    std::vector<uint8_t> file(kHeadersSize + 2 * kSectionSize, 0);
    IMAGE_DOS_HEADER dos = {};
    dos.e_magic = IMAGE_DOS_SIGNATURE;
    dos.e_lfanew = 0x40;
    std::memcpy(file.data(), &dos, sizeof(dos));
    IMAGE_NT_HEADERS32 nt = {};
    nt.Signature = IMAGE_NT_SIGNATURE;
    nt.FileHeader.NumberOfSections = 2;
    nt.FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
    nt.FileHeader.TimeDateStamp = 0x11111111;
    nt.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG] = {2 * kSectionAlignment,
                                                                    sizeof(IMAGE_DEBUG_DIRECTORY)};
    std::memcpy(file.data() + dos.e_lfanew, &nt, sizeof(nt));
    IMAGE_SECTION_HEADER sections[2] = {};
    std::memcpy(sections[0].Name, ".text", 5);
    std::memcpy(sections[1].Name, ".rdata", 6);
    for (uint32_t i = 0; i < 2; ++i) {
        sections[i].VirtualAddress = (i + 1) * kSectionAlignment;
        sections[i].SizeOfRawData = kSectionSize;
        sections[i].PointerToRawData = static_cast<DWORD>(kHeadersSize + i * kSectionSize);
    }
    std::memcpy(file.data() + dos.e_lfanew + sizeof(nt), sections, sizeof(sections));
    std::memset(file.data() + kHeadersSize, 0xC3, 16);
    IMAGE_DEBUG_DIRECTORY debug = {};
    debug.TimeDateStamp = 0x11111111;
    debug.Type = IMAGE_DEBUG_TYPE_CODEVIEW;
    debug.SizeOfData = 24;
    debug.PointerToRawData = static_cast<DWORD>(kHeadersSize + kSectionSize + 0x40);
    std::memcpy(file.data() + kHeadersSize + kSectionSize, &debug, sizeof(debug));
    std::memcpy(file.data() + debug.PointerToRawData, "RSDS0123456789abcdef", 20);
    return file;
}

}  // namespace

void RunNativeTests() {
    const std::vector<uint8_t> image = TestImage();
    const uint64_t identity = native::ImageIdentity(image.data(), image.size());
    Check(identity != 0, "native: a PE file has an identity");

    std::vector<uint8_t> relinked = image;
    relinked[0x40 + offsetof(IMAGE_NT_HEADERS32, FileHeader) +
             offsetof(IMAGE_FILE_HEADER, TimeDateStamp)] = 0x22;
    relinked[kHeadersSize + kSectionSize + offsetof(IMAGE_DEBUG_DIRECTORY, TimeDateStamp)] = 0x22;
    relinked[kHeadersSize + kSectionSize + 0x40 + 4] = 'X';
    Check(native::ImageIdentity(relinked.data(), relinked.size()) == identity,
          "native: a new link time and PDB signature keep the identity");

    std::vector<uint8_t> changed = image;
    changed[kHeadersSize + 3] = 0x90;
    Check(native::ImageIdentity(changed.data(), changed.size()) != identity,
          "native: other code changes the identity");
    Check(native::ImageIdentity(image.data(), 16) == 0, "native: a short file has no identity");
}

}  // namespace tests
