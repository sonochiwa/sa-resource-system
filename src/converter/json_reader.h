#pragma once

#include <string>
#include <string_view>
#include <vector>

// A parsed JSON value. The verifier reads glTF extras and texture folder
// manifests back with it, so object members keep their file order.
class JsonValue {
public:
    enum class Type {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object,
    };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<JsonValue> items;
    std::vector<std::string> memberNames;
    std::vector<JsonValue> memberValues;

    bool IsObject() const { return type == Type::Object; }
    bool IsArray() const { return type == Type::Array; }
    bool IsNumber() const { return type == Type::Number; }
    bool IsString() const { return type == Type::String; }
    bool IsBool() const { return type == Type::Bool; }

    // The member of an object, or nullptr.
    const JsonValue* Find(std::string_view key) const;
    // The member's value when it has that type; fallback otherwise.
    std::string StringOr(std::string_view key, const std::string& fallback) const;
    double NumberOr(std::string_view key, double fallback) const;
    bool BoolOr(std::string_view key, bool fallback) const;
};

bool ParseJson(std::string_view source, JsonValue& value, std::string& error);
