#include "vfs/logical_path.h"

#include <cstring>
#include <vector>

namespace vfs {
namespace {

char LowerAscii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

// Every character a Windows file name holds, since a mod is a folder or a zip
// of the same files: no control character and none of < > : " | ? *. ASCII
// only, because a zip without the UTF-8 flag stores other characters in code
// page 437, so they would differ between the zip and the folder. No comma:
// CFileLoader::LoadLine (0x536F80, cmp cl,2Ch at 0x536FB7) turns every comma
// into a space in the level, IDE and IPL lines that name paths and models.
bool IsPathCharacter(char c) {
    return c >= ' ' && c <= '~' && std::strchr("<>:\"|?*,", c) == nullptr;
}

// Windows drops a trailing space or dot from a file name.
bool EndsInSpaceOrDot(std::string_view segment) {
    return segment.back() == ' ' || segment.back() == '.';
}

std::vector<std::string_view> Split(std::string_view path) {
    std::vector<std::string_view> segments;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = path.find_first_of("/\\", start);
        const size_t stop = end == std::string_view::npos ? path.size() : end;
        segments.push_back(path.substr(start, stop - start));
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return segments;
}

}  // namespace

bool IsValidLogicalPath(std::string_view path) {
    if (path.empty()) {
        return false;
    }
    for (std::string_view segment : Split(path)) {
        if (segment.empty() || segment == "." || segment == ".." || EndsInSpaceOrDot(segment)) {
            return false;
        }
        for (char c : segment) {
            if (!IsPathCharacter(c)) {
                return false;
            }
        }
    }
    return true;
}

std::string PathKey(std::string_view path) {
    std::string key(path);
    for (char& c : key) {
        c = c == '\\' ? '/' : LowerAscii(c);
    }
    return key;
}

std::string_view LastSegment(std::string_view path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

std::string_view ParentPath(std::string_view path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? std::string_view() : path.substr(0, slash);
}

std::string DecodeUri(std::string_view uri) {
    const auto hex = [](char c) {
        return c >= '0' && c <= '9'   ? c - '0'
               : c >= 'a' && c <= 'f' ? c - 'a' + 10
               : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                      : -1;
    };
    std::string decoded;
    for (size_t i = 0; i < uri.size(); ++i) {
        const int high = uri[i] == '%' && i + 2 < uri.size() ? hex(uri[i + 1]) : -1;
        const int low = high >= 0 ? hex(uri[i + 2]) : -1;
        if (low >= 0) {
            decoded += static_cast<char>(high * 16 + low);
            i += 2;
        } else {
            decoded += uri[i];
        }
    }
    return decoded;
}

std::string EncodeUri(std::string_view path) {
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string encoded;
    for (const char c : path) {
        const bool plain = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                           (c >= '0' && c <= '9') || std::strchr("-._~!$&'()*+,;=:@/", c);
        if (plain && c != '\0') {
            encoded += c;
        } else {
            const auto byte = static_cast<unsigned char>(c);
            encoded += '%';
            encoded += kHex[byte >> 4];
            encoded += kHex[byte & 0xF];
        }
    }
    return encoded;
}

bool ResolveRelative(std::string_view directory, std::string_view reference, std::string& out) {
    std::vector<std::string_view> segments;
    if (!directory.empty()) {
        segments = Split(directory);
    }
    for (std::string_view segment : Split(reference)) {
        if (segment.empty() || segment == ".") {
            continue;
        }
        if (segment == "..") {
            if (segments.empty()) {
                return false;
            }
            segments.pop_back();
            continue;
        }
        segments.push_back(segment);
    }
    out.clear();
    for (std::string_view segment : segments) {
        if (!out.empty()) {
            out += '/';
        }
        out.append(segment.data(), segment.size());
    }
    return !out.empty();
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (LowerAscii(a[i]) != LowerAscii(b[i])) {
            return false;
        }
    }
    return true;
}

}  // namespace vfs
