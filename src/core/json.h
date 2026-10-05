#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace core {

// A parsed JSON document node. Asset data, texture folder manifests and glTF
// extras are small, so the whole tree is kept in memory.
class JsonValue {
public:
    enum class Kind { kNull, kBool, kNumber, kString, kArray, kObject };

    bool IsObject() const { return kind_ == Kind::kObject; }
    bool IsArray() const { return kind_ == Kind::kArray; }
    bool IsString() const { return kind_ == Kind::kString; }
    bool IsNumber() const { return kind_ == Kind::kNumber; }
    bool IsBool() const { return kind_ == Kind::kBool; }

    bool AsBool(bool fallback) const { return IsBool() ? boolean_ : fallback; }
    double AsNumber(double fallback) const { return IsNumber() ? number_ : fallback; }
    std::string AsString(const char* fallback) const { return IsString() ? string_ : fallback; }
    const std::vector<JsonValue>& Items() const { return items_; }
    const std::vector<std::pair<std::string, JsonValue>>& Members() const { return members_; }

    // The member with that key, or nullptr when this is not an object or the
    // key is absent.
    const JsonValue* Find(const char* key) const;

    // Member helpers that fall back when the key is missing or has another type.
    std::string StringOr(const char* key, const char* fallback) const;
    double NumberOr(const char* key, double fallback) const;
    bool BoolOr(const char* key, bool fallback) const;

private:
    friend class JsonParser;

    Kind kind_ = Kind::kNull;
    bool boolean_ = false;
    double number_ = 0.0;
    std::string string_;
    std::vector<JsonValue> items_;
    std::vector<std::pair<std::string, JsonValue>> members_;
};

// Parses a complete JSON text. On failure `error` names the byte offset.
bool ParseJson(const char* text, size_t length, JsonValue& out, std::string& error);

}  // namespace core
