#include "converter/file_io.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <system_error>

namespace {

std::string DescribeErrno(int code) {
    char buffer[128];
    strerror_s(buffer, sizeof(buffer), code);
    return buffer;
}

}

std::string PathToUtf8(const std::filesystem::path& path) {
    return path.u8string();
}

bool ReadFileBytes(const std::filesystem::path& path, std::vector<uint8_t>& bytes,
                   std::string& error) {
    FILE* file = nullptr;
    const errno_t openResult = _wfopen_s(&file, path.c_str(), L"rb");
    if (openResult != 0 || file == nullptr) {
        error = "cannot open " + PathToUtf8(path) + ": " + DescribeErrno(openResult);
        return false;
    }
    _fseeki64(file, 0, SEEK_END);
    const long long size = _ftelli64(file);
    _fseeki64(file, 0, SEEK_SET);
    if (size < 0) {
        std::fclose(file);
        error = "cannot determine the size of " + PathToUtf8(path);
        return false;
    }
    bytes.resize(static_cast<size_t>(size));
    const size_t read = bytes.empty() ? 0 : std::fread(bytes.data(), 1, bytes.size(), file);
    std::fclose(file);
    if (read != bytes.size()) {
        error = "short read from " + PathToUtf8(path);
        return false;
    }
    return true;
}

bool ReadFileLines(const std::filesystem::path& path, std::vector<std::string>& lines,
                   std::string& error) {
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes, error)) {
        return false;
    }
    std::string current;
    for (uint8_t byte : bytes) {
        if (byte == '\n') {
            lines.push_back(current);
            current.clear();
        } else {
            current.push_back(static_cast<char>(byte));
        }
    }
    if (!current.empty()) {
        lines.push_back(current);
    }
    return true;
}

bool WriteFileBytes(const std::filesystem::path& path, const void* data, size_t size,
                    std::string& error) {
    FILE* file = nullptr;
    const errno_t openResult = _wfopen_s(&file, path.c_str(), L"wb");
    if (openResult != 0 || file == nullptr) {
        error = "cannot create " + PathToUtf8(path) + ": " + DescribeErrno(openResult);
        return false;
    }
    const size_t written = size == 0 ? 0 : std::fwrite(data, 1, size, file);
    const bool closed = std::fclose(file) == 0;
    if (written != size || !closed) {
        error = "cannot write " + PathToUtf8(path);
        return false;
    }
    return true;
}

bool WriteFileText(const std::filesystem::path& path, std::string_view text, std::string& error) {
    return WriteFileBytes(path, text.data(), text.size(), error);
}

bool MakeDirectories(const std::filesystem::path& directory, std::string& error) {
    std::error_code code;
    std::filesystem::create_directories(directory, code);
    if (code) {
        error = "cannot create " + PathToUtf8(directory) + ": " + code.message();
        return false;
    }
    return true;
}
