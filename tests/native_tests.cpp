#include "native_tests.h"

#include "native/cache_claim.h"
#include "native/image_identity.h"
#include "native/store_files.h"
#include "test_support.h"

#include <windows.h>

#include <cstddef>
#include <cstring>
#include <filesystem>
#include <string>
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

void TestImageIdentity() {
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

// The stale folders a cache directory holds.
std::vector<std::wstring> StaleFolders(const std::wstring& cache) {
    std::vector<std::wstring> folders;
    for (const auto& entry : std::filesystem::directory_iterator(cache)) {
        if (entry.is_directory() && entry.path().filename().wstring().rfind(L"stale-", 0) == 0) {
            folders.push_back(entry.path().wstring());
        }
    }
    return folders;
}

// A cache belongs to one build: another identity, another format version or
// a missing build.txt (a swap a crash cut short) moves every entry aside,
// and the stale folders are deleted without touching anything else.
void TestCacheClaim() {
    const std::wstring game = TemporaryDirectory(L"claim");
    const std::wstring cache = game + L"\\cache";
    const std::wstring texture = cache + L"\\textures\\ab\\entry.dds";
    const std::wstring native = cache + L"\\native\\vehicles\\infernus.txd.0000000000000001";
    WriteFile(game + L"\\content\\vehicles\\infernus\\asset.json", "{}");

    Check(native::ClaimCache(cache, 1, 5) && Exists(cache + L"\\build.txt"),
          "native: a new cache directory gets build.txt");
    WriteFile(texture, "dds");
    WriteFile(native, "txd");
    WriteFile(cache + L"\\index.bin", "index");
    Check(native::ClaimCache(cache, 1, 5) && Exists(texture) && Exists(native) &&
              StaleFolders(cache).empty(),
          "native: the cache of the same build stays");

    Check(native::ClaimCache(cache, 2, 5), "native: another build claims the cache");
    const std::vector<std::wstring> stale = StaleFolders(cache);
    Check(stale.size() == 1 && !Exists(texture) && !Exists(native) &&
              !Exists(cache + L"\\index.bin") && Exists(stale[0] + L"\\index.bin") &&
              Exists(stale[0] + L"\\native\\vehicles\\infernus.txd.0000000000000001"),
          "native: another build's cache moves into a stale folder whole");
    Check(ReadFile(cache + L"\\build.txt").find("0000000000000002") != std::string::npos,
          "native: build.txt names the new build");
    Check(native::ClaimCache(cache, 2, 6) && StaleFolders(cache).size() == 2,
          "native: another cache format version is stale too");

    WriteFile(texture, "dds");
    DeleteFileW((cache + L"\\build.txt").c_str());
    Check(native::ClaimCache(cache, 2, 6) && !Exists(texture) && StaleFolders(cache).size() == 3,
          "native: a cache without build.txt is stale");

    native::DeleteStaleCaches(cache);
    Check(StaleFolders(cache).empty() && Exists(cache + L"\\build.txt") &&
              Exists(game + L"\\content\\vehicles\\infernus\\asset.json"),
          "native: stale folders are deleted and nothing else");
}

// One file per name: a newer stamp replaces the older file, and of two files
// of one name that a start left behind, the newer stays.
void TestStoreFiles() {
    const std::wstring root = TemporaryDirectory(L"store") + L"\\native";
    native::StoreFiles files;
    files.Open(root);
    native::StoredFile first;
    native::StoredFile second;
    Check(files.Write("vehicles/infernus.txd", 1, {1, 2, 3}, first) && Exists(first.path),
          "native: a file is written");
    Check(files.Write("vehicles/infernus.txd", 2, {4, 5}, second) && Exists(second.path) &&
              !Exists(first.path),
          "native: a newer stamp replaces the older file");
    native::StoredFile found;
    Check(!files.Find("vehicles/infernus.txd", 1, found) &&
              files.Find("vehicles/infernus.txd", 2, found) && found.path == second.path &&
              found.size == 2,
          "native: only the newer stamp is found");

    const std::wstring older = root + L"\\peds\\male01.dff.0000000000000007";
    const std::wstring newer = root + L"\\peds\\male01.dff.0000000000000008";
    WriteFile(older, "old");
    WriteFile(newer, "new");
    const HANDLE handle = CreateFileW(older.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    // 1 January 2000.
    const FILETIME past = {0x256D4000, 0x01BF53EB};
    SetFileTime(handle, nullptr, nullptr, &past);
    CloseHandle(handle);
    native::StoreFiles reopened;
    reopened.Open(root);
    Check(!Exists(older) && Exists(newer) && reopened.Find("peds/male01.dff", 8, found) &&
              reopened.Find("vehicles/infernus.txd", 2, found),
          "native: of two files of one name the newer stays");
}

}  // namespace

void RunNativeTests() {
    TestImageIdentity();
    TestCacheClaim();
    TestStoreFiles();
}

}  // namespace tests
