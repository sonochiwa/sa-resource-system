#include "converter/json_writer.h"

#include <cstdio>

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
    if (scopeEmpty.empty()) {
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
    text += ": ";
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

void JsonWriter::Bool(bool value) {
    BeforeValue();
    text += value ? "true" : "false";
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

void JsonWriter::BoolField(std::string_view key, bool value) {
    Key(key);
    Bool(value);
}

void JsonWriter::Double(double value) {
    BeforeValue();
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.9g", value);
    text += buffer;
}

void JsonWriter::DoubleField(std::string_view key, double value) {
    Key(key);
    Double(value);
}
