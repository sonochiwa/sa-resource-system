#pragma once

#include "core/json.h"

#include <string>
#include <vector>

// Comparison and wording helpers for the schema validator's messages.
namespace validate {

// Deep equality of two JSON values, numbers compared by value.
bool JsonEquals(const core::JsonValue& a, const core::JsonValue& b);

// A short JSON rendering of a value: strings quoted, long arrays and
// objects elided.
std::string JsonPreview(const core::JsonValue& value);

// "a string", "an integer", ... for the value's JSON type.
std::string JsonTypeName(const core::JsonValue& value);

// "a string or null" for the schema type names.
std::string TypeList(const std::vector<std::string>& types);

// Why a value is not in an enum: the allowed values, shortened for long
// enums, and the closest one when the value looks like a typo.
std::string EnumMessage(const core::JsonValue& values, const core::JsonValue& value);

// The closest candidate by case-insensitive edit distance, or empty when
// none is within two edits.
std::string ClosestName(const std::string& text, const std::vector<std::string>& candidates);

// Why a value matched a "not" schema: "must not have "a" or "b"" for the
// required-key forms the schemas use.
std::string ForbiddenMessage(const core::JsonValue& negated);

// The condition of an if schema as a message prefix: "when role is
// "dummy"", "when role is not "root"", "with "effect"".
std::string DescribeCondition(const core::JsonValue& condition, bool holds);

size_t Utf8Length(const std::string& text);
std::string EscapeJson(const std::string& text);
std::string Join(const std::vector<std::string>& parts, const std::string& separator);

}  // namespace validate
