#include "converter/json_reader.h"

#include <cstdint>
#include <cstdlib>

namespace {

// Deeper nesting than any glTF or manifest needs; guards the recursion.
constexpr int kMaxDepth = 64;

class Parser {
public:
    explicit Parser(std::string_view source) : input(source) {}

    bool Parse(JsonValue& value, std::string& error) {
        const bool ok = ParseValue(value, 0) && AtEnd();
        if (!ok) {
            error = message.empty() ? "unexpected text" : message;
            error += " at offset " + std::to_string(position);
        }
        return ok;
    }

private:
    bool Fail(const char* what) {
        if (message.empty()) {
            message = what;
        }
        return false;
    }

    void SkipSpace() {
        while (position < input.size() &&
               (input[position] == ' ' || input[position] == '\t' || input[position] == '\r' ||
                input[position] == '\n')) {
            ++position;
        }
    }

    bool AtEnd() {
        SkipSpace();
        return position == input.size() || Fail("text after the value");
    }

    bool Consume(char expected) {
        SkipSpace();
        if (position < input.size() && input[position] == expected) {
            ++position;
            return true;
        }
        return false;
    }

    bool Literal(std::string_view word) {
        if (input.substr(position, word.size()) != word) {
            return Fail("unknown literal");
        }
        position += word.size();
        return true;
    }

    bool ParseValue(JsonValue& value, int depth) {
        if (depth > kMaxDepth) {
            return Fail("nesting too deep");
        }
        SkipSpace();
        if (position >= input.size()) {
            return Fail("unexpected end");
        }
        const char c = input[position];
        if (c == '{') {
            return ParseObject(value, depth);
        }
        if (c == '[') {
            return ParseArray(value, depth);
        }
        if (c == '"') {
            value.type = JsonValue::Type::String;
            return ParseString(value.text);
        }
        if (c == 't' || c == 'f') {
            value.type = JsonValue::Type::Bool;
            value.boolean = c == 't';
            return Literal(value.boolean ? "true" : "false");
        }
        if (c == 'n') {
            value.type = JsonValue::Type::Null;
            return Literal("null");
        }
        return ParseNumber(value);
    }

    bool ParseNumber(JsonValue& value) {
        const size_t begin = position;
        while (position < input.size()) {
            const char c = input[position];
            const bool numeric = (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' ||
                                 c == 'e' || c == 'E';
            if (!numeric) {
                break;
            }
            ++position;
        }
        const std::string token(input.substr(begin, position - begin));
        char* end = nullptr;
        value.number = std::strtod(token.c_str(), &end);
        value.type = JsonValue::Type::Number;
        return (!token.empty() && end == token.c_str() + token.size()) || Fail("bad number");
    }

    static void AppendUtf8(std::string& out, uint32_t code) {
        if (code < 0x80) {
            out.push_back(static_cast<char>(code));
        } else if (code < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
    }

    bool ParseEscape(std::string& out) {
        if (position >= input.size()) {
            return Fail("unexpected end in an escape");
        }
        const char c = input[position++];
        switch (c) {
        case '"':
        case '\\':
        case '/':
            out.push_back(c);
            return true;
        case 'b':
            out.push_back('\b');
            return true;
        case 'f':
            out.push_back('\f');
            return true;
        case 'n':
            out.push_back('\n');
            return true;
        case 'r':
            out.push_back('\r');
            return true;
        case 't':
            out.push_back('\t');
            return true;
        case 'u': {
            if (position + 4 > input.size()) {
                return Fail("short unicode escape");
            }
            const std::string hex(input.substr(position, 4));
            position += 4;
            char* end = nullptr;
            const unsigned long code = std::strtoul(hex.c_str(), &end, 16);
            if (end != hex.c_str() + 4) {
                return Fail("bad unicode escape");
            }
            AppendUtf8(out, static_cast<uint32_t>(code));
            return true;
        }
        default:
            return Fail("unknown escape");
        }
    }

    bool ParseString(std::string& out) {
        ++position;
        while (position < input.size()) {
            const char c = input[position++];
            if (c == '"') {
                return true;
            }
            if (c == '\\') {
                if (!ParseEscape(out)) {
                    return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return Fail("unterminated string");
    }

    bool ParseArray(JsonValue& value, int depth) {
        value.type = JsonValue::Type::Array;
        ++position;
        if (Consume(']')) {
            return true;
        }
        do {
            value.items.emplace_back();
            if (!ParseValue(value.items.back(), depth + 1)) {
                return false;
            }
        } while (Consume(','));
        return Consume(']') || Fail("expected ']'");
    }

    bool ParseObject(JsonValue& value, int depth) {
        value.type = JsonValue::Type::Object;
        ++position;
        if (Consume('}')) {
            return true;
        }
        do {
            SkipSpace();
            if (position >= input.size() || input[position] != '"') {
                return Fail("expected a member name");
            }
            value.memberNames.emplace_back();
            if (!ParseString(value.memberNames.back())) {
                return false;
            }
            if (!Consume(':')) {
                return Fail("expected ':'");
            }
            value.memberValues.emplace_back();
            if (!ParseValue(value.memberValues.back(), depth + 1)) {
                return false;
            }
        } while (Consume(','));
        return Consume('}') || Fail("expected '}'");
    }

    std::string_view input;
    size_t position = 0;
    std::string message;
};

}

const JsonValue* JsonValue::Find(std::string_view key) const {
    for (size_t i = 0; i < memberNames.size(); ++i) {
        if (memberNames[i] == key) {
            return &memberValues[i];
        }
    }
    return nullptr;
}

std::string JsonValue::StringOr(std::string_view key, const std::string& fallback) const {
    const JsonValue* member = Find(key);
    return member != nullptr && member->IsString() ? member->text : fallback;
}

double JsonValue::NumberOr(std::string_view key, double fallback) const {
    const JsonValue* member = Find(key);
    return member != nullptr && member->IsNumber() ? member->number : fallback;
}

bool JsonValue::BoolOr(std::string_view key, bool fallback) const {
    const JsonValue* member = Find(key);
    return member != nullptr && member->IsBool() ? member->boolean : fallback;
}

bool ParseJson(std::string_view source, JsonValue& value, std::string& error) {
    value = JsonValue{};
    return Parser(source).Parse(value, error);
}
