#include "vfs/logical_path.h"

#include <vector>

namespace vfs {
namespace {

char LowerAscii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool IsPathCharacter(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '-' || c == '.';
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
        if (segment.empty() || segment == "." || segment == "..") {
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
