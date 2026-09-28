#include "vfs/streaming_order.h"

#include "core/json.h"

namespace vfs {
namespace {

constexpr double kFormatVersion = 1.0;

bool ReadList(const core::JsonValue& root, const char* key, std::vector<std::string>& list,
              std::string& error) {
    const core::JsonValue* value = root.Find(key);
    if (!value) {
        return true;
    }
    if (!value->IsArray()) {
        error = std::string(key) + " is not an array";
        return false;
    }
    for (const core::JsonValue& item : value->Items()) {
        if (!item.IsString() || item.AsString("").empty()) {
            error = std::string(key) + " holds an entry that is not a name";
            return false;
        }
        list.push_back(item.AsString(""));
    }
    return true;
}

}  // namespace

bool ParseStreamingOrder(const std::string& text, StreamingOrder& order, std::string& error) {
    core::JsonValue root;
    if (!core::ParseJson(text.data(), text.size(), root, error)) {
        return false;
    }
    if (!root.IsObject() || root.NumberOr("formatVersion", 0.0) != kFormatVersion) {
        error = "not a formatVersion 1 object";
        return false;
    }
    order = StreamingOrder();
    return ReadList(root, "resources", order.resources, error) &&
           ReadList(root, "textureDictionaries", order.textureDictionaries, error) &&
           ReadList(root, "animationBlocks", order.animationBlocks, error);
}

}  // namespace vfs
