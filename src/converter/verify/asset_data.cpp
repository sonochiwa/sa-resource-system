#include "converter/verify/asset_data.h"

#include "core/json.h"
#include "registry/asset.h"
#include "registry/glb_facts.h"
#include "vfs/asset_paths.h"

namespace verify {

namespace {

constexpr const char* kNodeKeys[] = {"role", "collisionBounds", "floatKeys"};

bool IsNodeKey(const std::string& key) {
    for (const char* name : kNodeKeys) {
        if (key == name) {
            return true;
        }
    }
    return false;
}

bool SameValue(const JsonValue& a, const JsonValue& b) {
    if (a.type != b.type) {
        return false;
    }
    switch (a.type) {
    case JsonValue::Type::Bool:
        return a.boolean == b.boolean;
    case JsonValue::Type::Number:
        return a.number == b.number;
    case JsonValue::Type::String:
        return a.text == b.text;
    case JsonValue::Type::Array:
        if (a.items.size() != b.items.size()) {
            return false;
        }
        for (size_t i = 0; i < a.items.size(); ++i) {
            if (!SameValue(a.items[i], b.items[i])) {
                return false;
            }
        }
        return true;
    case JsonValue::Type::Object:
        if (a.memberNames.size() != b.memberNames.size()) {
            return false;
        }
        for (size_t i = 0; i < a.memberNames.size(); ++i) {
            const JsonValue* other = b.Find(a.memberNames[i]);
            if (other == nullptr || !SameValue(a.memberValues[i], *other)) {
                return false;
            }
        }
        return true;
    default:
        return true;
    }
}

}

bool ReadAssetData(const std::filesystem::path& glbPath, JsonValue& data, std::string& error) {
    registry::GlbFacts facts;
    core::JsonValue parsed;
    if (!registry::ReadGlbFacts(glbPath.wstring(), facts, error) ||
        !registry::ParseAssetData(facts, parsed, error)) {
        return false;
    }
    return ParseJson(facts.rootData, data, error);
}

std::string RegistryType(const std::string& assetPath, const std::filesystem::path& glbPath) {
    registry::GlbFacts facts;
    core::JsonValue data;
    std::string error;
    if (!registry::ReadGlbFacts(glbPath.wstring(), facts, error) ||
        !registry::ParseAssetData(facts, data, error)) {
        return std::string();
    }
    return registry::TypeName(registry::TypeOf(vfs::AssetCategoryOf(assetPath + ".glb"), data));
}

bool SameAssetData(const JsonValue& data, const std::string& expected, std::string& difference) {
    JsonValue wanted;
    std::string error;
    if (!ParseJson(expected, wanted, error)) {
        difference = "the expected data is no JSON: " + error;
        return false;
    }
    for (size_t i = 0; i < wanted.memberNames.size(); ++i) {
        const JsonValue* value = data.Find(wanted.memberNames[i]);
        if (value == nullptr || !SameValue(wanted.memberValues[i], *value)) {
            difference = wanted.memberNames[i] + (value ? " differs" : " is missing");
            return false;
        }
    }
    for (const std::string& name : data.memberNames) {
        if (!IsNodeKey(name) && wanted.Find(name) == nullptr) {
            difference = name + " is not expected";
            return false;
        }
    }
    return true;
}

}
