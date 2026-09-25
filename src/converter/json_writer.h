#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Streaming JSON text builder with two-space indentation. Field helpers are
// named by type so string literals never silently convert to bool.
class JsonWriter {
public:
    void BeginObject();
    void EndObject();
    void BeginArray();
    void EndArray();
    void Key(std::string_view key);

    void String(std::string_view value);
    void UInt(uint64_t value);
    void Bool(bool value);
    // Finite values only; JSON has no NaN or infinity.
    void Double(double value);

    void BeginObjectField(std::string_view key);
    void BeginArrayField(std::string_view key);
    void StringField(std::string_view key, std::string_view value);
    void UIntField(std::string_view key, uint64_t value);
    void BoolField(std::string_view key, bool value);
    void DoubleField(std::string_view key, double value);

    const std::string& Text() const { return text; }

private:
    void BeforeValue();
    void Close(char bracket);
    void NewLine();

    std::string text;
    // One entry per open object or array: true until its first member is written.
    std::vector<bool> scopeEmpty;
    bool afterKey = false;
};
