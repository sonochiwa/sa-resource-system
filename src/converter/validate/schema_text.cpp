#include "converter/validate/schema_text.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace validate {
namespace {

constexpr size_t kPreviewCharacters = 40;
constexpr size_t kPreviewItems = 4;
// Enums longer than this are listed by their first values only.
constexpr size_t kListedEnumValues = 12;
constexpr size_t kMaxTypoDistance = 2;

std::string Lower(const std::string& text) {
    std::string lower = text;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower;
}

size_t EditDistance(const std::string& a, const std::string& b) {
    std::vector<size_t> row(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j) {
        row[j] = j;
    }
    for (size_t i = 1; i <= a.size(); ++i) {
        size_t diagonal = row[0];
        row[0] = i;
        for (size_t j = 1; j <= b.size(); ++j) {
            const size_t above = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] != b[j - 1])});
            diagonal = above;
        }
    }
    return row[b.size()];
}

std::string Quote(const std::string& key) {
    return "\"" + key + "\"";
}

// The keys a {"required": [...]} schema, or an anyOf of such schemas, names.
void CollectRequired(const core::JsonValue& schema, std::vector<std::string>& keys) {
    if (const core::JsonValue* required = schema.Find("required")) {
        for (const core::JsonValue& key : required->Items()) {
            keys.push_back(Quote(key.AsString("")));
        }
    }
    if (const core::JsonValue* any = schema.Find("anyOf")) {
        for (const core::JsonValue& branch : any->Items()) {
            CollectRequired(branch, keys);
        }
    }
}

}  // namespace

bool JsonEquals(const core::JsonValue& a, const core::JsonValue& b) {
    if (a.IsNumber() || b.IsNumber()) {
        return a.IsNumber() && b.IsNumber() && a.AsNumber(0.0) == b.AsNumber(0.0);
    }
    if (a.IsString() || b.IsString()) {
        return a.IsString() && b.IsString() && a.AsString("") == b.AsString("");
    }
    if (a.IsBool() || b.IsBool()) {
        return a.IsBool() && b.IsBool() && a.AsBool(false) == b.AsBool(false);
    }
    if (a.IsArray() || b.IsArray()) {
        if (!a.IsArray() || !b.IsArray() || a.Items().size() != b.Items().size()) {
            return false;
        }
        for (size_t i = 0; i < a.Items().size(); ++i) {
            if (!JsonEquals(a.Items()[i], b.Items()[i])) {
                return false;
            }
        }
        return true;
    }
    if (a.IsObject() || b.IsObject()) {
        if (!a.IsObject() || !b.IsObject() || a.Members().size() != b.Members().size()) {
            return false;
        }
        for (const auto& [key, value] : a.Members()) {
            const core::JsonValue* other = b.Find(key.c_str());
            if (!other || !JsonEquals(value, *other)) {
                return false;
            }
        }
        return true;
    }
    return true;
}

std::string JsonPreview(const core::JsonValue& value) {
    if (value.IsString()) {
        const std::string text = value.AsString("");
        return text.size() > kPreviewCharacters
                   ? Quote(text.substr(0, kPreviewCharacters) + "...")
                   : Quote(text);
    }
    if (value.IsNumber()) {
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.9g", value.AsNumber(0.0));
        return buffer;
    }
    if (value.IsBool()) {
        return value.AsBool(false) ? "true" : "false";
    }
    if (value.IsArray()) {
        std::vector<std::string> items;
        for (size_t i = 0; i < value.Items().size() && i < kPreviewItems; ++i) {
            items.push_back(JsonPreview(value.Items()[i]));
        }
        if (value.Items().size() > kPreviewItems) {
            items.push_back("...");
        }
        return "[" + Join(items, ", ") + "]";
    }
    if (value.IsObject()) {
        return value.Members().empty() ? "{}" : "{...}";
    }
    return "null";
}

std::string JsonTypeName(const core::JsonValue& value) {
    if (value.IsString()) {
        return "a string";
    }
    if (value.IsNumber()) {
        const double x = value.AsNumber(0.0);
        return static_cast<double>(static_cast<long long>(x)) == x ? "an integer" : "a number";
    }
    if (value.IsBool()) {
        return "a boolean";
    }
    if (value.IsArray()) {
        return "an array";
    }
    return value.IsObject() ? "an object" : "null";
}

std::string TypeList(const std::vector<std::string>& types) {
    std::vector<std::string> names;
    for (const std::string& type : types) {
        if (type == "null") {
            names.push_back("null");
        } else if (type == "integer" || type == "object" || type == "array") {
            names.push_back("an " + type);
        } else {
            names.push_back("a " + type);
        }
    }
    return Join(names, " or ");
}

std::string ClosestName(const std::string& text, const std::vector<std::string>& candidates) {
    std::string best;
    size_t bestDistance = kMaxTypoDistance + 1;
    for (const std::string& candidate : candidates) {
        const size_t distance = EditDistance(Lower(text), Lower(candidate));
        if (distance < bestDistance) {
            bestDistance = distance;
            best = candidate;
        }
    }
    return best;
}

std::string EnumMessage(const core::JsonValue& values, const core::JsonValue& value) {
    std::vector<std::string> listed;
    std::vector<std::string> names;
    for (const core::JsonValue& item : values.Items()) {
        if (listed.size() < kListedEnumValues) {
            listed.push_back(JsonPreview(item));
        }
        if (item.IsString()) {
            names.push_back(item.AsString(""));
        }
    }
    const size_t count = values.Items().size();
    std::string message = JsonPreview(value) + " is not an allowed value; use " +
                          (count > kListedEnumValues ? "one of the " + std::to_string(count) +
                                                           " values, such as "
                                                     : std::string("one of ")) +
                          Join(listed, ", ");
    if (value.IsString()) {
        const std::string closest = ClosestName(value.AsString(""), names);
        if (!closest.empty()) {
            message += " (did you mean \"" + closest + "\"?)";
        }
    }
    return message;
}

std::string ForbiddenMessage(const core::JsonValue& negated) {
    std::vector<std::string> keys;
    CollectRequired(negated, keys);
    return keys.empty() ? "matches a combination the format forbids"
                        : "must not have " + Join(keys, " or ");
}

std::string DescribeCondition(const core::JsonValue& condition, bool holds) {
    if (const core::JsonValue* properties = condition.Find("properties")) {
        for (const auto& [key, rule] : properties->Members()) {
            if (const core::JsonValue* constant = rule.Find("const")) {
                return "when " + key + (holds ? " is " : " is not ") + JsonPreview(*constant);
            }
            if (const core::JsonValue* values = rule.Find("enum")) {
                std::vector<std::string> names;
                for (const core::JsonValue& item : values->Items()) {
                    names.push_back(JsonPreview(item));
                }
                return "when " + key + (holds ? " is " : " is not ") + Join(names, " or ");
            }
        }
    }
    std::vector<std::string> keys;
    CollectRequired(condition, keys);
    return keys.empty() ? std::string() : (holds ? "with " : "without ") + Join(keys, " and ");
}

size_t Utf8Length(const std::string& text) {
    size_t length = 0;
    for (unsigned char c : text) {
        length += (c & 0xC0) != 0x80;
    }
    return length;
}

std::string EscapeJson(const std::string& text) {
    std::string escaped;
    for (char c : text) {
        if (c == '"' || c == '\\') {
            escaped += '\\';
        }
        escaped += c;
    }
    return escaped;
}

std::string Join(const std::vector<std::string>& parts, const std::string& separator) {
    std::string joined;
    for (size_t i = 0; i < parts.size(); ++i) {
        joined += (i == 0 ? "" : separator) + parts[i];
    }
    return joined;
}

}  // namespace validate
