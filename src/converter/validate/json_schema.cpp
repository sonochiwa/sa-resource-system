#include "converter/validate/json_schema.h"

#include "converter/validate/schema_text.h"

#include <cmath>
#include <set>

namespace validate {
namespace {

using Keys = std::set<std::string>;
using Issues = std::vector<SchemaIssue>;

bool IsNull(const core::JsonValue& value) {
    return !value.IsObject() && !value.IsArray() && !value.IsString() && !value.IsNumber() &&
           !value.IsBool();
}

bool TypeMatches(const core::JsonValue& value, const std::string& type) {
    if (type == "integer") {
        return value.IsNumber() && std::floor(value.AsNumber(0.0)) == value.AsNumber(0.0);
    }
    return (type == "number" && value.IsNumber()) || (type == "string" && value.IsString()) ||
           (type == "object" && value.IsObject()) || (type == "array" && value.IsArray()) ||
           (type == "boolean" && value.IsBool()) || (type == "null" && IsNull(value));
}

std::string Child(const std::string& at, const std::string& key) {
    return at.empty() ? key : at + "." + key;
}

std::string Element(const std::string& at, size_t index) {
    return at + "[" + std::to_string(index) + "]";
}

class Evaluator {
public:
    explicit Evaluator(const JsonSchema& schema) : schema_(schema) {}

    // With issues == nullptr the call only probes. `evaluated` collects the
    // keys of the instance that this schema and its passing subschemas
    // evaluated, for unevaluatedProperties. `when` prefixes messages with
    // the condition of the if that led here.
    bool Eval(const core::JsonValue& s, const core::JsonValue& v, const std::string& at,
              Issues* issues, Keys& evaluated, const std::string& when) const {
        if (!s.IsObject()) {
            return !(s.IsBool() && !s.AsBool(true));
        }
        if (!CheckType(s, v, at, issues, when)) {
            return false;
        }
        bool ok = CheckValue(s, v, at, issues, when);
        ok = CheckNumber(s, v, at, issues, when) && ok;
        ok = CheckString(s, v, at, issues, when) && ok;
        ok = CheckArray(s, v, at, issues, when) && ok;
        ok = CheckObject(s, v, at, issues, evaluated, when) && ok;
        ok = CheckApplicators(s, v, at, issues, evaluated, when) && ok;
        ok = CheckUnevaluated(s, v, at, issues, evaluated, when) && ok;
        return ok;
    }

private:
    static void Add(Issues* issues, SchemaIssue::Kind kind, const std::string& at,
                    const std::string& when, const std::string& message) {
        if (issues) {
            issues->push_back({kind, at, when.empty() ? message : when + ": " + message});
        }
    }

    bool CheckType(const core::JsonValue& s, const core::JsonValue& v, const std::string& at,
                   Issues* issues, const std::string& when) const {
        const core::JsonValue* type = s.Find("type");
        if (!type) {
            return true;
        }
        std::vector<std::string> allowed;
        if (type->IsString()) {
            allowed.push_back(type->AsString(""));
        }
        for (const core::JsonValue& item : type->Items()) {
            allowed.push_back(item.AsString(""));
        }
        for (const std::string& name : allowed) {
            if (TypeMatches(v, name)) {
                return true;
            }
        }
        Add(issues, SchemaIssue::Kind::kInvalid, at, when,
            "expected " + TypeList(allowed) + ", found " + JsonTypeName(v) + " " +
                JsonPreview(v));
        return false;
    }

    bool CheckValue(const core::JsonValue& s, const core::JsonValue& v, const std::string& at,
                    Issues* issues, const std::string& when) const {
        bool ok = true;
        if (const core::JsonValue* values = s.Find("enum")) {
            bool found = false;
            for (const core::JsonValue& item : values->Items()) {
                found = found || JsonEquals(item, v);
            }
            if (!found) {
                Add(issues, SchemaIssue::Kind::kInvalid, at, when, EnumMessage(*values, v));
                ok = false;
            }
        }
        if (const core::JsonValue* constant = s.Find("const")) {
            if (!JsonEquals(*constant, v)) {
                Add(issues, SchemaIssue::Kind::kInvalid, at, when,
                    "must be " + JsonPreview(*constant) + ", found " + JsonPreview(v));
                ok = false;
            }
        }
        return ok;
    }

    bool CheckNumber(const core::JsonValue& s, const core::JsonValue& v, const std::string& at,
                     Issues* issues, const std::string& when) const {
        if (!v.IsNumber()) {
            return true;
        }
        const double x = v.AsNumber(0.0);
        struct Bound {
            const char* key;
            bool (*fails)(double value, double bound);
            const char* text;
        };
        static const Bound kBounds[] = {
            {"minimum", [](double a, double b) { return a < b; }, "at least"},
            {"maximum", [](double a, double b) { return a > b; }, "at most"},
            {"exclusiveMinimum", [](double a, double b) { return a <= b; }, "greater than"},
            {"exclusiveMaximum", [](double a, double b) { return a >= b; }, "less than"},
        };
        bool ok = true;
        for (const Bound& bound : kBounds) {
            const core::JsonValue* limit = s.Find(bound.key);
            if (limit && limit->IsNumber() && bound.fails(x, limit->AsNumber(0.0))) {
                Add(issues, SchemaIssue::Kind::kInvalid, at, when,
                    JsonPreview(v) + " is out of range: must be " + bound.text + " " +
                        JsonPreview(*limit));
                ok = false;
            }
        }
        return ok;
    }

    bool CheckString(const core::JsonValue& s, const core::JsonValue& v, const std::string& at,
                     Issues* issues, const std::string& when) const {
        if (!v.IsString()) {
            return true;
        }
        const std::string text = v.AsString("");
        const size_t length = Utf8Length(text);
        bool ok = true;
        const core::JsonValue* minLength = s.Find("minLength");
        if (minLength && length < minLength->AsNumber(0.0)) {
            Add(issues, SchemaIssue::Kind::kInvalid, at, when,
                JsonPreview(v) + " is too short: at least " + JsonPreview(*minLength) +
                    " characters");
            ok = false;
        }
        const core::JsonValue* maxLength = s.Find("maxLength");
        if (maxLength && length > maxLength->AsNumber(0.0)) {
            Add(issues, SchemaIssue::Kind::kInvalid, at, when,
                JsonPreview(v) + " is " + std::to_string(length) + " characters long; at most " +
                    JsonPreview(*maxLength) + " are allowed");
            ok = false;
        }
        const core::JsonValue* pattern = s.Find("pattern");
        if (pattern && pattern->IsString()) {
            const std::regex* compiled = schema_.Pattern(pattern->AsString(""));
            if (compiled && !std::regex_search(text, *compiled)) {
                Add(issues, SchemaIssue::Kind::kInvalid, at, when,
                    JsonPreview(v) + " does not match the pattern " + pattern->AsString(""));
                ok = false;
            }
        }
        return ok;
    }

    bool CheckArray(const core::JsonValue& s, const core::JsonValue& v, const std::string& at,
                    Issues* issues, const std::string& when) const {
        if (!v.IsArray()) {
            return true;
        }
        const std::vector<core::JsonValue>& items = v.Items();
        bool ok = true;
        const core::JsonValue* minItems = s.Find("minItems");
        if (minItems && items.size() < minItems->AsNumber(0.0)) {
            Add(issues, SchemaIssue::Kind::kInvalid, at, when,
                "has " + std::to_string(items.size()) + " entries; at least " +
                    JsonPreview(*minItems) + " are required");
            ok = false;
        }
        const core::JsonValue* maxItems = s.Find("maxItems");
        if (maxItems && items.size() > maxItems->AsNumber(0.0)) {
            Add(issues, SchemaIssue::Kind::kInvalid, at, when,
                "has " + std::to_string(items.size()) + " entries; at most " +
                    JsonPreview(*maxItems) + " are allowed");
            ok = false;
        }
        const core::JsonValue* unique = s.Find("uniqueItems");
        for (size_t i = 0; unique && unique->AsBool(false) && i < items.size(); ++i) {
            for (size_t j = i + 1; j < items.size(); ++j) {
                if (JsonEquals(items[i], items[j])) {
                    Add(issues, SchemaIssue::Kind::kInvalid, Element(at, j), when,
                        JsonPreview(items[j]) + " repeats entry " + std::to_string(i));
                    ok = false;
                }
            }
        }
        if (const core::JsonValue* schema = s.Find("items")) {
            for (size_t i = 0; i < items.size(); ++i) {
                Keys unused;
                ok = Eval(*schema, items[i], Element(at, i), issues, unused, "") && ok;
            }
        }
        return ok;
    }

    bool CheckObject(const core::JsonValue& s, const core::JsonValue& v, const std::string& at,
                     Issues* issues, Keys& evaluated, const std::string& when) const {
        if (!v.IsObject()) {
            return true;
        }
        bool ok = true;
        if (const core::JsonValue* required = s.Find("required")) {
            for (const core::JsonValue& key : required->Items()) {
                if (!v.Find(key.AsString("").c_str())) {
                    Add(issues, SchemaIssue::Kind::kInvalid, at, when,
                        "missing required key \"" + key.AsString("") + "\"");
                    ok = false;
                }
            }
        }
        const core::JsonValue* properties = s.Find("properties");
        const core::JsonValue* additional = s.Find("additionalProperties");
        const core::JsonValue* names = s.Find("propertyNames");
        for (const auto& [key, value] : v.Members()) {
            const core::JsonValue* schema = properties ? properties->Find(key.c_str()) : nullptr;
            Keys unused;
            if (schema) {
                ok = Eval(*schema, value, Child(at, key), issues, unused, "") && ok;
                evaluated.insert(key);
            } else if (additional && additional->IsBool() && !additional->AsBool(true)) {
                Add(issues, SchemaIssue::Kind::kUnknownKey, Child(at, key), when,
                    "unknown key \"" + key + "\"");
                ok = false;
            } else if (additional && additional->IsObject()) {
                ok = Eval(*additional, value, Child(at, key), issues, unused, "") && ok;
                evaluated.insert(key);
            }
            if (names) {
                core::JsonValue name;
                std::string error;
                const std::string quoted = "\"" + EscapeJson(key) + "\"";
                core::ParseJson(quoted.data(), quoted.size(), name, error);
                ok = Eval(*names, name, Child(at, key), issues, unused, "key name") && ok;
            }
        }
        return ok;
    }

    bool CheckApplicators(const core::JsonValue& s, const core::JsonValue& v,
                          const std::string& at, Issues* issues, Keys& evaluated,
                          const std::string& when) const {
        bool ok = CheckReference(s, v, at, issues, evaluated, when);
        if (const core::JsonValue* all = s.Find("allOf")) {
            for (const core::JsonValue& schema : all->Items()) {
                ok = Eval(schema, v, at, issues, evaluated, when) && ok;
            }
        }
        ok = CheckAlternatives(s, v, at, issues, evaluated, when) && ok;
        if (const core::JsonValue* negated = s.Find("not")) {
            Keys unused;
            if (Eval(*negated, v, at, nullptr, unused, "")) {
                Add(issues, SchemaIssue::Kind::kInvalid, at, when, ForbiddenMessage(*negated));
                ok = false;
            }
        }
        return CheckCondition(s, v, at, issues, evaluated) && ok;
    }

    bool CheckReference(const core::JsonValue& s, const core::JsonValue& v, const std::string& at,
                        Issues* issues, Keys& evaluated, const std::string& when) const {
        const core::JsonValue* reference = s.Find("$ref");
        if (!reference) {
            return true;
        }
        const core::JsonValue* target = schema_.Resolve(reference->AsString(""));
        if (!target) {
            Add(issues, SchemaIssue::Kind::kInvalid, at, when,
                "schema error: unknown $ref " + reference->AsString(""));
            return false;
        }
        return Eval(*target, v, at, issues, evaluated, when);
    }

    // anyOf and oneOf: the passing branches are found by probing; the
    // message of a failure lists why each branch failed.
    bool CheckAlternatives(const core::JsonValue& s, const core::JsonValue& v,
                           const std::string& at, Issues* issues, Keys& evaluated,
                           const std::string& when) const {
        bool ok = true;
        for (const char* keyword : {"anyOf", "oneOf"}) {
            const core::JsonValue* branches = s.Find(keyword);
            if (!branches) {
                continue;
            }
            size_t passed = 0;
            std::vector<std::string> reasons;
            for (const core::JsonValue& branch : branches->Items()) {
                Issues found;
                Keys keys;
                if (Eval(branch, v, at, &found, keys, "")) {
                    ++passed;
                    evaluated.insert(keys.begin(), keys.end());
                } else if (!found.empty()) {
                    reasons.push_back(found.front().message);
                }
            }
            const bool one = keyword[0] == 'o';
            if (passed == 0) {
                Add(issues, SchemaIssue::Kind::kInvalid, at, when,
                    "matches none of the allowed forms (" + Join(reasons, "; or ") + ")");
                ok = false;
            } else if (one && passed > 1) {
                Add(issues, SchemaIssue::Kind::kInvalid, at, when,
                    "matches more than one allowed form");
                ok = false;
            }
        }
        return ok;
    }

    bool CheckCondition(const core::JsonValue& s, const core::JsonValue& v, const std::string& at,
                        Issues* issues, Keys& evaluated) const {
        const core::JsonValue* condition = s.Find("if");
        if (!condition) {
            return true;
        }
        Keys keys;
        const bool holds = Eval(*condition, v, at, nullptr, keys, "");
        const core::JsonValue* branch = s.Find(holds ? "then" : "else");
        if (holds) {
            evaluated.insert(keys.begin(), keys.end());
        }
        if (!branch) {
            return true;
        }
        // A branch that pulls in a whole definition reports its own issues
        // without the condition in front of each.
        const std::string context =
            branch->Find("$ref") ? std::string() : DescribeCondition(*condition, holds);
        return Eval(*branch, v, at, issues, evaluated, context);
    }

    bool CheckUnevaluated(const core::JsonValue& s, const core::JsonValue& v,
                          const std::string& at, Issues* issues, const Keys& evaluated,
                          const std::string& when) const {
        const core::JsonValue* rule = s.Find("unevaluatedProperties");
        if (!rule || !v.IsObject() || !rule->IsBool() || rule->AsBool(true)) {
            return true;
        }
        bool ok = true;
        for (const auto& [key, value] : v.Members()) {
            if (evaluated.count(key) == 0) {
                Add(issues, SchemaIssue::Kind::kUnknownKey, Child(at, key), when,
                    "unknown key \"" + key + "\"");
                ok = false;
            }
        }
        return ok;
    }

    const JsonSchema& schema_;
};

}  // namespace

bool JsonSchema::Load(const std::string& text, std::string& error) {
    patterns_.clear();
    if (!core::ParseJson(text.data(), text.size(), root_, error) || !root_.IsObject()) {
        error = "schema is not a JSON object: " + error;
        return false;
    }
    return true;
}

const core::JsonValue* JsonSchema::Resolve(const std::string& pointer) const {
    if (pointer.empty() || pointer == "#") {
        return &root_;
    }
    if (pointer.compare(0, 2, "#/") != 0) {
        return nullptr;
    }
    const core::JsonValue* node = &root_;
    size_t start = 2;
    while (node && start <= pointer.size()) {
        const size_t slash = pointer.find('/', start);
        const std::string token =
            pointer.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        node = node->Find(token.c_str());
        if (slash == std::string::npos) {
            break;
        }
        start = slash + 1;
    }
    return node;
}

const std::regex* JsonSchema::Pattern(const std::string& pattern) const {
    auto found = patterns_.find(pattern);
    if (found == patterns_.end()) {
        std::unique_ptr<std::regex> compiled;
        try {
            compiled = std::make_unique<std::regex>(pattern, std::regex::ECMAScript);
        } catch (const std::regex_error&) {
            compiled.reset();
        }
        found = patterns_.emplace(pattern, std::move(compiled)).first;
    }
    return found->second.get();
}

bool JsonSchema::Validate(const core::JsonValue& instance, const std::string& pointer,
                          std::vector<SchemaIssue>& issues) const {
    const core::JsonValue* schema = Resolve(pointer);
    if (!schema) {
        issues.push_back({SchemaIssue::Kind::kInvalid, "", "schema error: no " + pointer});
        return false;
    }
    Keys evaluated;
    return Evaluator(*this).Eval(*schema, instance, "", &issues, evaluated, "");
}

}  // namespace validate
