#include "core/json.h"

#include <cstdlib>
#include <cstring>

namespace core {

// Recursive-descent parser over one buffer. Nesting is limited so a hostile
// file cannot exhaust the stack of the game thread.
class JsonParser {
public:
    JsonParser(const char* text, size_t length)
        : cursor_(text), begin_(text), end_(text + length) {}

    bool ParseDocument(JsonValue& out, std::string& error) {
        const bool ok = ParseValue(out, 0) && (SkipSpace(), cursor_ == end_);
        if (!ok) {
            error = "invalid JSON near byte " + std::to_string(cursor_ - begin_);
        }
        return ok;
    }

private:
    static constexpr int kMaxDepth = 64;

    void SkipSpace() {
        while (cursor_ < end_ &&
               (*cursor_ == ' ' || *cursor_ == '\t' || *cursor_ == '\n' || *cursor_ == '\r')) {
            ++cursor_;
        }
    }

    bool Consume(char expected) {
        SkipSpace();
        if (cursor_ < end_ && *cursor_ == expected) {
            ++cursor_;
            return true;
        }
        return false;
    }

    bool Literal(const char* word) {
        const size_t length = std::strlen(word);
        if (static_cast<size_t>(end_ - cursor_) < length ||
            std::memcmp(cursor_, word, length) != 0) {
            return false;
        }
        cursor_ += length;
        return true;
    }

    bool ParseValue(JsonValue& out, int depth) {
        if (depth > kMaxDepth) {
            return false;
        }
        SkipSpace();
        if (cursor_ >= end_) {
            return false;
        }
        switch (*cursor_) {
        case '{':
            return ParseObject(out, depth);
        case '[':
            return ParseArray(out, depth);
        case '"':
            out.kind_ = JsonValue::Kind::kString;
            return ParseString(out.string_);
        case 't':
            out.kind_ = JsonValue::Kind::kBool;
            out.boolean_ = true;
            return Literal("true");
        case 'f':
            out.kind_ = JsonValue::Kind::kBool;
            out.boolean_ = false;
            return Literal("false");
        case 'n':
            out.kind_ = JsonValue::Kind::kNull;
            return Literal("null");
        default:
            return ParseNumber(out);
        }
    }

    bool ParseObject(JsonValue& out, int depth) {
        out.kind_ = JsonValue::Kind::kObject;
        ++cursor_;
        if (Consume('}')) {
            return true;
        }
        do {
            SkipSpace();
            std::string key;
            if (cursor_ >= end_ || *cursor_ != '"' || !ParseString(key) || !Consume(':')) {
                return false;
            }
            out.members_.emplace_back(std::move(key), JsonValue());
            if (!ParseValue(out.members_.back().second, depth + 1)) {
                return false;
            }
        } while (Consume(','));
        return Consume('}');
    }

    bool ParseArray(JsonValue& out, int depth) {
        out.kind_ = JsonValue::Kind::kArray;
        ++cursor_;
        if (Consume(']')) {
            return true;
        }
        do {
            out.items_.emplace_back();
            if (!ParseValue(out.items_.back(), depth + 1)) {
                return false;
            }
        } while (Consume(','));
        return Consume(']');
    }

    bool ParseNumber(JsonValue& out) {
        const char* start = cursor_;
        while (cursor_ < end_ && std::strchr("+-0123456789.eE", *cursor_) != nullptr) {
            ++cursor_;
        }
        if (cursor_ == start) {
            return false;
        }
        const std::string digits(start, cursor_);
        char* parsedEnd = nullptr;
        out.kind_ = JsonValue::Kind::kNumber;
        out.number_ = std::strtod(digits.c_str(), &parsedEnd);
        return parsedEnd == digits.c_str() + digits.size();
    }

    static void AppendUtf8(std::string& text, unsigned codePoint) {
        if (codePoint < 0x80) {
            text += static_cast<char>(codePoint);
        } else if (codePoint < 0x800) {
            text += static_cast<char>(0xC0 | (codePoint >> 6));
            text += static_cast<char>(0x80 | (codePoint & 0x3F));
        } else {
            text += static_cast<char>(0xE0 | (codePoint >> 12));
            text += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
            text += static_cast<char>(0x80 | (codePoint & 0x3F));
        }
    }

    bool ParseEscape(std::string& text) {
        if (cursor_ >= end_) {
            return false;
        }
        const char code = *cursor_++;
        switch (code) {
        case '"': case '\\': case '/': text += code; return true;
        case 'b': text += '\b'; return true;
        case 'f': text += '\f'; return true;
        case 'n': text += '\n'; return true;
        case 'r': text += '\r'; return true;
        case 't': text += '\t'; return true;
        case 'u': {
            if (end_ - cursor_ < 4) {
                return false;
            }
            const std::string hex(cursor_, cursor_ + 4);
            char* hexEnd = nullptr;
            const unsigned long value = std::strtoul(hex.c_str(), &hexEnd, 16);
            if (hexEnd != hex.c_str() + 4) {
                return false;
            }
            cursor_ += 4;
            AppendUtf8(text, static_cast<unsigned>(value));
            return true;
        }
        default:
            return false;
        }
    }

    bool ParseString(std::string& text) {
        ++cursor_;
        while (cursor_ < end_) {
            const char c = *cursor_++;
            if (c == '"') {
                return true;
            }
            if (c == '\\') {
                if (!ParseEscape(text)) {
                    return false;
                }
            } else {
                text += c;
            }
        }
        return false;
    }

    const char* cursor_;
    const char* begin_;
    const char* end_;
};

const JsonValue* JsonValue::Find(const char* key) const {
    if (kind_ != Kind::kObject) {
        return nullptr;
    }
    for (const auto& member : members_) {
        if (member.first == key) {
            return &member.second;
        }
    }
    return nullptr;
}

std::string JsonValue::StringOr(const char* key, const char* fallback) const {
    const JsonValue* value = Find(key);
    return value && value->IsString() ? value->string_ : std::string(fallback);
}

double JsonValue::NumberOr(const char* key, double fallback) const {
    const JsonValue* value = Find(key);
    return value ? value->AsNumber(fallback) : fallback;
}

bool JsonValue::BoolOr(const char* key, bool fallback) const {
    const JsonValue* value = Find(key);
    return value ? value->AsBool(fallback) : fallback;
}

bool ParseJson(const char* text, size_t length, JsonValue& out, std::string& error) {
    out = JsonValue();
    if (length >= 3 && std::memcmp(text, "\xEF\xBB\xBF", 3) == 0) {
        text += 3;
        length -= 3;
    }
    JsonParser parser(text, length);
    return parser.ParseDocument(out, error);
}

}  // namespace core
