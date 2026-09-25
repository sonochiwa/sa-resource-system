#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

std::string ToLowerAscii(std::string_view text);
std::string TrimAscii(std::string_view text);

// Returns the text up to the first NUL, never reading past capacity bytes.
std::string ReadFixedString(const uint8_t* bytes, size_t capacity);

// Splits an IDE or DAT line into fields separated by commas and whitespace.
std::vector<std::string> SplitFields(std::string_view line);

// Splits "name.ext" into a lower-case stem and a lower-case extension.
void SplitFileName(std::string_view fileName, std::string& stem, std::string& extension);

std::string FormatHex(uint32_t value, int digits);
