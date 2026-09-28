#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Streaming JSON text builder, indented by two spaces or compact on one line.
// Field helpers are named by type so string literals never silently convert
// to bool.
class JsonWriter {
public:
    JsonWriter() = default;
    explicit JsonWriter(bool compactOutput) : compact(compactOutput) {}

    void BeginObject();
    void EndObject();
    void BeginArray();
    void EndArray();
    void Key(std::string_view key);

    void String(std::string_view value);
    void UInt(uint64_t value);
    void Int(int64_t value);
    void Bool(bool value);
    void Null();
    // Finite values only; JSON has no NaN or infinity.
    void Double(double value);
    // Seventeen significant digits: reads back as the same double.
    void ExactDouble(double value);
    // The shortest decimal that reads back as the same single-precision value.
    void Float(float value);

    void BeginObjectField(std::string_view key);
    void BeginArrayField(std::string_view key);
    void StringField(std::string_view key, std::string_view value);
    void UIntField(std::string_view key, uint64_t value);
    void IntField(std::string_view key, int64_t value);
    void BoolField(std::string_view key, bool value);
    void NullField(std::string_view key);
    void DoubleField(std::string_view key, double value);
    void FloatField(std::string_view key, float value);

    const std::string& Text() const { return text; }

private:
    void BeforeValue();
    void Close(char bracket);
    void NewLine();

    std::string text;
    // One entry per open object or array: true until its first member is written.
    std::vector<bool> scopeEmpty;
    bool afterKey = false;
    bool compact = false;
};
