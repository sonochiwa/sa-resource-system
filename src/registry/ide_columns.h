#pragma once

#include "core/json.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// Column formatting shared by the IDE line builders.
namespace registry {

struct NamedBit {
    const char* name;
    uint32_t bit;
};

// A number as the IDE parsers read it back without loss (%.9g keeps a float).
std::string FormatNumber(double value);

// ORs the bits of every name in a manifest array; an unknown name fails.
bool NamesToBits(const core::JsonValue* names, const NamedBit* table, size_t count,
                 uint32_t& bits, std::string& error);

// Index of a name in a table of names, -1 when absent.
int IndexOfName(std::string_view name, const char* const* names, size_t count);

// An animationBlock value as the IDE writes it: the name or "null".
std::string AnimationBlockColumn(const core::JsonValue& manifest, const char* key);

// A required number member; fails naming the key when it is missing.
bool RequireNumber(const core::JsonValue& manifest, const char* key, double& value,
                   std::string& error);
bool RequireString(const core::JsonValue& manifest, const char* key, std::string& value,
                   std::string& error);

}  // namespace registry
