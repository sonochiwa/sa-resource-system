#include "converter/json_writer.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void AppendEscaped(std::string& out, std::string_view value) {
    out.push_back('"');
    for (char c : value) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else if (byte < 0x20 || byte >= 0x7F) {
            // Game file names are ASCII; any other byte is written as the
            // Latin-1 code point so the output stays valid UTF-8.
            char escape[8];
            std::snprintf(escape, sizeof(escape), "\\u%04x", byte);
            out += escape;
        } else {
            out.push_back(c);
        }
    }
    out.push_back('"');
}

}

void JsonWriter::NewLine() {
    if (compact) {
        return;
    }
    text.push_back('\n');
    text.append(scopeEmpty.size() * 2, ' ');
}

void JsonWriter::BeforeValue() {
    if (afterKey) {
        afterKey = false;
        return;
    }
    if (!scopeEmpty.empty()) {
        if (!scopeEmpty.back()) {
            text.push_back(',');
        }
        scopeEmpty.back() = false;
        NewLine();
    }
}

void JsonWriter::Close(char bracket) {
    const bool empty = scopeEmpty.back();
    scopeEmpty.pop_back();
    if (!empty) {
        NewLine();
    }
    text.push_back(bracket);
    if (scopeEmpty.empty() && !compact) {
        text.push_back('\n');
    }
}

void JsonWriter::BeginObject() {
    BeforeValue();
    text.push_back('{');
    scopeEmpty.push_back(true);
}

void JsonWriter::EndObject() {
    Close('}');
}

void JsonWriter::BeginArray() {
    BeforeValue();
    text.push_back('[');
    scopeEmpty.push_back(true);
}

void JsonWriter::EndArray() {
    Close(']');
}

void JsonWriter::Key(std::string_view key) {
    BeforeValue();
    AppendEscaped(text, key);
    text += compact ? ":" : ": ";
    afterKey = true;
}

void JsonWriter::String(std::string_view value) {
    BeforeValue();
    AppendEscaped(text, value);
}

void JsonWriter::UInt(uint64_t value) {
    BeforeValue();
    text += std::to_string(value);
}

void JsonWriter::Int(int64_t value) {
    BeforeValue();
    text += std::to_string(value);
}

void JsonWriter::Bool(bool value) {
    BeforeValue();
    text += value ? "true" : "false";
}

void JsonWriter::Null() {
    BeforeValue();
    text += "null";
}

void JsonWriter::BeginObjectField(std::string_view key) {
    Key(key);
    BeginObject();
}

void JsonWriter::BeginArrayField(std::string_view key) {
    Key(key);
    BeginArray();
}

void JsonWriter::StringField(std::string_view key, std::string_view value) {
    Key(key);
    String(value);
}

void JsonWriter::UIntField(std::string_view key, uint64_t value) {
    Key(key);
    UInt(value);
}

void JsonWriter::IntField(std::string_view key, int64_t value) {
    Key(key);
    Int(value);
}

void JsonWriter::BoolField(std::string_view key, bool value) {
    Key(key);
    Bool(value);
}

void JsonWriter::NullField(std::string_view key) {
    Key(key);
    Null();
}

void JsonWriter::Double(double value) {
    BeforeValue();
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.9g", value);
    text += buffer;
}

void JsonWriter::ExactDouble(double value) {
    BeforeValue();
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.17g", value);
    text += buffer;
}

void JsonWriter::DoubleField(std::string_view key, double value) {
    Key(key);
    Double(value);
}

void JsonWriter::Float(float value) {
    BeforeValue();
    char buffer[48];
    const double number = static_cast<double>(value);
    // Nine significant digits always round-trip a float; fewer usually do and
    // read as the value the data was authored with (0.7 instead of 0.699999988).
    int digits = 1;
    for (; digits < 9; ++digits) {
        std::snprintf(buffer, sizeof(buffer), "%.*g", digits, number);
        if (std::strtof(buffer, nullptr) == value) {
            break;
        }
    }
    std::snprintf(buffer, sizeof(buffer), "%.*g", digits, number);
    // %g switches to an exponent once the digits run out before the decimal
    // point; whole numbers such as 1400 read better written out.
    const double magnitude = std::fabs(number);
    if (std::strchr(buffer, 'e') != nullptr && magnitude >= 1e-4 && magnitude < 1e15) {
        const int exponent = static_cast<int>(std::floor(std::log10(magnitude)));
        const int places = digits - 1 - exponent > 0 ? digits - 1 - exponent : 0;
        std::snprintf(buffer, sizeof(buffer), "%.*f", places, number);
    }
    text += buffer;
}

void JsonWriter::FloatField(std::string_view key, float value) {
    Key(key);
    Float(value);
}
