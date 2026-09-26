#include "vfs/zip_extract.h"

#include "core/module.h"
#include "vfs/logical_path.h"

#include "miniz.h"

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

namespace vfs {
namespace {

struct FileStamp {
    uint64_t size = 0;
    uint64_t writeTime = 0;
};

bool StampOf(const std::wstring& path, FileStamp& stamp) {
    WIN32_FILE_ATTRIBUTE_DATA data = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        return false;
    }
    stamp.size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    stamp.writeTime = (static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) |
                      data.ftLastWriteTime.dwLowDateTime;
    return true;
}

std::string StampText(const FileStamp& stamp) {
    return std::to_string(stamp.size) + " " + std::to_string(stamp.writeTime) + "\n";
}

bool StampMatches(const std::wstring& stampPath, const std::string& expected) {
    FILE* file = _wfopen(stampPath.c_str(), L"rb");
    if (!file) {
        return false;
    }
    char text[64] = {};
    const size_t read = std::fread(text, 1, sizeof(text) - 1, file);
    std::fclose(file);
    return std::string(text, read) == expected;
}

bool WriteText(const std::wstring& path, const std::string& text) {
    FILE* file = _wfopen(path.c_str(), L"wb");
    if (!file) {
        return false;
    }
    const bool ok = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    return std::fclose(file) == 0 && ok;
}

size_t WriteToFile(void* opaque, mz_uint64, const void* data, size_t size) {
    DWORD written = 0;
    const BOOL ok = WriteFile(static_cast<HANDLE>(opaque), data, static_cast<DWORD>(size),
                              &written, nullptr);
    return ok && written == size ? size : 0;
}

bool ExtractEntry(mz_zip_archive& zip, mz_uint index, const std::wstring& directory,
                  std::string& error) {
    mz_zip_archive_file_stat stat = {};
    if (!mz_zip_reader_file_stat(&zip, index, &stat)) {
        error = "unreadable entry " + std::to_string(index);
        return false;
    }
    if (stat.m_is_directory) {
        return true;
    }
    std::string name = stat.m_filename;
    for (char& c : name) {
        c = c == '\\' ? '/' : c;
    }
    std::string normalized;
    if (name.empty() || name[0] == '/' || name.find(':') != std::string::npos ||
        !ResolveRelative("", name, normalized) || normalized != name) {
        error = "entry " + name + " leaves the archive root";
        return false;
    }
    if (!stat.m_is_supported) {
        error = "entry " + name + " uses an unsupported compression method";
        return false;
    }
    std::wstring path = directory + L"\\" + core::Widen(name);
    for (wchar_t& c : path) {
        c = c == L'/' ? L'\\' : c;
    }
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), code);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = "cannot create " + core::Narrow(path) + " (error " +
                std::to_string(GetLastError()) + ")";
        return false;
    }
    const bool ok = mz_zip_reader_extract_to_callback(&zip, index, WriteToFile, file, 0) != 0;
    CloseHandle(file);
    if (!ok) {
        error = "entry " + name + ": " + mz_zip_get_error_string(mz_zip_get_last_error(&zip));
    }
    return ok;
}

bool ExtractAll(FILE* archive, uint64_t size, const std::wstring& directory, std::string& error) {
    mz_zip_archive zip = {};
    if (!mz_zip_reader_init_cfile(&zip, archive, size, 0)) {
        error = std::string("not a zip archive: ") +
                mz_zip_get_error_string(mz_zip_get_last_error(&zip));
        return false;
    }
    bool ok = true;
    const mz_uint count = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; i < count && ok; ++i) {
        ok = ExtractEntry(zip, i, directory, error);
    }
    mz_zip_reader_end(&zip);
    return ok;
}

}  // namespace

bool ExtractZip(const std::wstring& zipPath, const std::wstring& targetDirectory,
                std::string& error) {
    FileStamp stamp;
    if (!StampOf(zipPath, stamp)) {
        error = "cannot read " + core::Narrow(zipPath);
        return false;
    }
    const std::wstring stampPath = targetDirectory + L".stamp";
    const std::string expected = StampText(stamp);
    std::error_code code;
    if (StampMatches(stampPath, expected) && std::filesystem::is_directory(targetDirectory, code)) {
        return true;
    }

    std::filesystem::remove(stampPath, code);
    std::filesystem::remove_all(targetDirectory, code);
    std::filesystem::create_directories(targetDirectory, code);
    FILE* archive = _wfopen(zipPath.c_str(), L"rb");
    if (!archive) {
        error = "cannot open " + core::Narrow(zipPath);
        return false;
    }
    const bool ok = ExtractAll(archive, stamp.size, targetDirectory, error);
    std::fclose(archive);
    if (!ok) {
        std::filesystem::remove_all(targetDirectory, code);
        return false;
    }
    if (!WriteText(stampPath, expected)) {
        error = "cannot write " + core::Narrow(stampPath);
        return false;
    }
    return true;
}

}  // namespace vfs
