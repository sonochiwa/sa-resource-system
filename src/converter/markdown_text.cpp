#include "converter/markdown_text.h"

#include <cstdio>

void AppendTableHeader(std::string& out, const std::vector<Column>& columns) {
    std::string separator = "|";
    out += "|";
    for (const Column& column : columns) {
        out += " " + column.title + " |";
        separator += column.align == Align::Right ? " ---: |" : " --- |";
    }
    out += "\n" + separator + "\n";
}

void AppendTableRow(std::string& out, const std::vector<std::string>& cells) {
    out += "|";
    for (const std::string& cell : cells) {
        std::string escaped;
        for (char c : cell) {
            if (c == '|') {
                escaped += "\\|";
            } else {
                escaped.push_back(c);
            }
        }
        out += " " + escaped + " |";
    }
    out += "\n";
}

std::string Code(const std::string& text) {
    return "`" + text + "`";
}

std::string FormatCount(uint64_t value) {
    std::string digits = std::to_string(value);
    std::string result;
    const size_t length = digits.size();
    for (size_t i = 0; i < length; ++i) {
        if (i > 0 && (length - i) % 3 == 0) {
            result.push_back(' ');
        }
        result.push_back(digits[i]);
    }
    return result;
}

std::string FormatPercent(uint64_t part, uint64_t whole) {
    char buffer[32];
    const double percent =
        whole == 0 ? 0.0 : 100.0 * static_cast<double>(part) / static_cast<double>(whole);
    std::snprintf(buffer, sizeof(buffer), "%.1f%%", percent);
    return buffer;
}

std::string FormatRatio(uint64_t numerator, uint64_t denominator) {
    char buffer[32];
    const double ratio = denominator == 0
                             ? 0.0
                             : static_cast<double>(numerator) / static_cast<double>(denominator);
    std::snprintf(buffer, sizeof(buffer), "%.2fx", ratio);
    return buffer;
}
