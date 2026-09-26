#include "registry/ide_columns.h"

#include <cstdio>

namespace registry {

std::string FormatNumber(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.9g", value);
    return text;
}

bool NamesToBits(const core::JsonValue* names, const NamedBit* table, size_t count,
                 uint32_t& bits, std::string& error) {
    bits = 0;
    if (!names) {
        return true;
    }
    for (const core::JsonValue& item : names->Items()) {
        const std::string name = item.AsString("");
        bool found = false;
        for (size_t i = 0; i < count && !found; ++i) {
            if (name == table[i].name) {
                bits |= table[i].bit;
                found = true;
            }
        }
        if (!found) {
            error = "unknown flag " + name;
            return false;
        }
    }
    return true;
}

int IndexOfName(std::string_view name, const char* const* names, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (name == names[i]) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string AnimationBlockColumn(const core::JsonValue& manifest, const char* key) {
    const core::JsonValue* block = manifest.Find(key);
    return block && block->IsString() && !block->AsString("").empty() ? block->AsString("")
                                                                        : "null";
}

bool RequireNumber(const core::JsonValue& manifest, const char* key, double& value,
                   std::string& error) {
    const core::JsonValue* member = manifest.Find(key);
    if (!member || !member->IsNumber()) {
        error = std::string("missing number ") + key;
        return false;
    }
    value = member->AsNumber(0.0);
    return true;
}

bool RequireString(const core::JsonValue& manifest, const char* key, std::string& value,
                   std::string& error) {
    const core::JsonValue* member = manifest.Find(key);
    if (!member || !member->IsString()) {
        error = std::string("missing string ") + key;
        return false;
    }
    value = member->AsString("");
    return true;
}

}  // namespace registry
