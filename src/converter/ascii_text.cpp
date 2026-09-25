#include "converter/ascii_text.h"

#include <cstdio>

namespace {

bool IsSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

}

std::string ToLowerAscii(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return result;
}

std::string TrimAscii(std::string_view text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && IsSpace(text[begin])) {
        ++begin;
    }
    while (end > begin && IsSpace(text[end - 1])) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string ReadFixedString(const uint8_t* bytes, size_t capacity) {
    size_t length = 0;
    while (length < capacity && bytes[length] != 0) {
        ++length;
    }
    return std::string(reinterpret_cast<const char*>(bytes), length);
}

std::vector<std::string> SplitFields(std::string_view line) {
    std::vector<std::string> fields;
    std::string current;
    for (char c : line) {
        if (c == ',' || IsSpace(c)) {
            if (!current.empty()) {
                fields.push_back(current);
                current.clear();
            }
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) {
        fields.push_back(current);
    }
    return fields;
}

void SplitFileName(std::string_view fileName, std::string& stem, std::string& extension) {
    const size_t dot = fileName.find_last_of('.');
    if (dot == std::string_view::npos) {
        stem = ToLowerAscii(fileName);
        extension.clear();
        return;
    }
    stem = ToLowerAscii(fileName.substr(0, dot));
    extension = ToLowerAscii(fileName.substr(dot + 1));
}

std::string FormatHex(uint32_t value, int digits) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "0x%0*X", digits, value);
    return buffer;
}
