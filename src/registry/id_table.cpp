#include "registry/id_table.h"

#include "core/file.h"
#include "core/json.h"
#include "core/module.h"

#include <cstdio>
#include <filesystem>
#include <system_error>

namespace registry {
namespace {

struct IdRange {
    int32_t first;
    int32_t last;
};

// Runs of IDs no vanilla IDE uses (research over the 57 IDEs of default.dat
// and gta.dat): the largest gap first, then the other gaps in ascending
// order. SA-MP places its own objects at 18631-19999, so the block above the
// highest vanilla ID comes last.
constexpr IdRange kFreeRanges[] = {
    {11682, 12799}, {6526, 6862},   {13891, 14382}, {14904, 15024},
    {15065, 15999}, {16791, 16999}, {18113, 18199}, {18631, 19999},
};

constexpr int32_t kLastReservedLowId = 999;
constexpr int32_t kCarGroupFillerId = 2000;
constexpr double kFormatVersion = 1.0;
constexpr double kMaxModelId = 19999.0;

}  // namespace

bool IdTable::Load(const std::wstring& path, std::vector<std::string>& notes) {
    ids_.clear();
    dirty_ = false;
    if (!core::FileExists(path)) {
        return true;
    }
    std::vector<uint8_t> bytes;
    core::JsonValue root;
    std::string error;
    if (!core::ReadWholeFile(path, bytes) ||
        !core::ParseJson(reinterpret_cast<const char*>(bytes.data()), bytes.size(), root,
                         error) ||
        !root.IsObject() || root.NumberOr("formatVersion", 0.0) != kFormatVersion) {
        notes.push_back("error: mods\\ids.json is unreadable (" + error +
                        "); new assets cannot load until it is fixed");
        return false;
    }
    const core::JsonValue* ids = root.Find("ids");
    if (!ids || !ids->IsObject()) {
        return true;
    }
    for (const auto& [key, value] : ids->Members()) {
        const double id = value.AsNumber(-1.0);
        if (id >= 0.0 && id <= kMaxModelId) {
            ids_[key] = static_cast<int32_t>(id);
        }
    }
    return true;
}

bool IdTable::Save(const std::wstring& path) {
    if (!dirty_) {
        return true;
    }
    std::string text = "{\n  \"formatVersion\": 1,\n  \"ids\": {";
    bool first = true;
    for (const auto& [key, id] : ids_) {
        text += first ? "\n" : ",\n";
        text += "    \"" + key + "\": " + std::to_string(id);
        first = false;
    }
    text += first ? "}\n}\n" : "\n  }\n}\n";
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), code);
    const std::wstring temporary = path + L".tmp";
    FILE* file = _wfopen(temporary.c_str(), L"wb");
    if (!file) {
        return false;
    }
    const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    if (std::fclose(file) != 0 || !written) {
        return false;
    }
    std::filesystem::rename(temporary, path, code);
    dirty_ = static_cast<bool>(code);
    return !code;
}

int32_t IdTable::Find(const std::string& key) const {
    auto found = ids_.find(key);
    return found != ids_.end() ? found->second : -1;
}

void IdTable::Assign(const std::string& key, int32_t id) {
    int32_t& stored = ids_[key];
    dirty_ = dirty_ || stored != id;
    stored = id;
}

int32_t AllocateId(const std::set<int32_t>& used) {
    for (const IdRange& range : kFreeRanges) {
        for (int32_t id = range.first; id <= range.last; ++id) {
            if (used.count(id) == 0) {
                return id;
            }
        }
    }
    return -1;
}

bool IsReservedId(int32_t id) {
    return id <= kLastReservedLowId || id == kCarGroupFillerId;
}

}  // namespace registry
