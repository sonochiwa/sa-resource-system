#pragma once

#include "core/json.h"

#include <map>
#include <memory>
#include <regex>
#include <string>
#include <vector>

// A validator for the part of JSON Schema 2020-12 the format's schemas use:
// type, enum, const, required, properties, additionalProperties,
// unevaluatedProperties, propertyNames, items, minItems, maxItems,
// uniqueItems, minimum, maximum, exclusiveMinimum, exclusiveMaximum,
// minLength, maxLength, pattern, allOf, anyOf, oneOf, not, if/then/else and
// $ref to a local JSON pointer. Other keywords are ignored, as a validator
// ignores unknown keywords.
namespace validate {

struct SchemaIssue {
    enum class Kind {
        kInvalid,
        // additionalProperties or unevaluatedProperties rejected a key.
        kUnknownKey,
    };
    Kind kind = Kind::kInvalid;
    // Where in the instance: "handling.transmission.gears", "colors[2]", or
    // empty for the instance itself.
    std::string location;
    std::string message;
};

class JsonSchema {
public:
    bool Load(const std::string& text, std::string& error);

    // Validates an instance against the subschema a pointer names: "#" for
    // the whole schema, "#/$defs/node" for a definition. False when any
    // issue was found; an unknown pointer is reported as an issue.
    bool Validate(const core::JsonValue& instance, const std::string& pointer,
                  std::vector<SchemaIssue>& issues) const;

    // The subschema a local pointer names, or nullptr.
    const core::JsonValue* Resolve(const std::string& pointer) const;

    // The compiled pattern; patterns are compiled once per schema.
    const std::regex* Pattern(const std::string& pattern) const;

private:
    core::JsonValue root_;
    mutable std::map<std::string, std::unique_ptr<std::regex>> patterns_;
};

}  // namespace validate
