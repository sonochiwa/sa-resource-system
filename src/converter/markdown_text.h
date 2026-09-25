#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Minimal Markdown building blocks for report.md.
enum class Align {
    Left,
    Right,
};

struct Column {
    std::string title;
    Align align = Align::Left;
};

void AppendTableHeader(std::string& out, const std::vector<Column>& columns);
void AppendTableRow(std::string& out, const std::vector<std::string>& cells);

// Wraps text in backticks for a table cell or list item.
std::string Code(const std::string& text);

std::string FormatCount(uint64_t value);
std::string FormatPercent(uint64_t part, uint64_t whole);
std::string FormatRatio(uint64_t numerator, uint64_t denominator);
