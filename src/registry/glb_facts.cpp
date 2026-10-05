#include "registry/glb_facts.h"

#include <windows.h>

#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace registry {
namespace {

constexpr uint32_t kGlbMagic = 0x46546C67;
constexpr uint32_t kJsonChunk = 0x4E4F534A;
// A JSON chunk larger than this is not a model the engine can load.
constexpr uint32_t kMaxJsonChunk = 64u << 20;
constexpr std::string_view kRootRole = "\"root\"";

bool ReadExact(HANDLE file, void* buffer, DWORD size) {
    DWORD read = 0;
    return ReadFile(file, buffer, size, &read, nullptr) && read == size;
}

bool ReadJsonChunk(const std::wstring& path, std::vector<char>& json, std::string& error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = "cannot open (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    uint32_t header[5] = {};
    bool ok = ReadExact(file, header, sizeof(header));
    ok = ok && header[0] == kGlbMagic && header[4] == kJsonChunk && header[3] <= kMaxJsonChunk;
    if (ok) {
        json.resize(header[3]);
        ok = ReadExact(file, json.data(), header[3]);
    }
    CloseHandle(file);
    if (!ok) {
        error = "not a glTF binary with a JSON chunk";
    }
    return ok;
}

// Walks a JSON text without building values: it skips what the facts do not
// need and hands the spans of the members they do to core::ParseJson.
class Scanner {
public:
    Scanner(const char* begin, const char* end) : cursor_(begin), end_(end) {}

    bool Document(GlbFacts& facts) {
        return Object([this, &facts](std::string_view key) {
            if (key == "nodes") {
                return Nodes(facts);
            }
            if (key == "extensions") {
                const char* start = cursor_;
                return SkipValue() && Variants(start, facts);
            }
            return SkipValue();
        }) && (SkipSpace(), cursor_ == end_);
    }

private:
    void SkipSpace() {
        while (cursor_ < end_ &&
               (*cursor_ == ' ' || *cursor_ == '\t' || *cursor_ == '\n' || *cursor_ == '\r')) {
            ++cursor_;
        }
    }

    bool At(char c) {
        SkipSpace();
        return cursor_ < end_ && *cursor_ == c;
    }

    // A string's text as written, escapes included.
    bool String(std::string_view& text) {
        if (!At('"')) {
            return false;
        }
        const char* start = ++cursor_;
        while (cursor_ < end_ && *cursor_ != '"') {
            if (*cursor_ == '\\' && ++cursor_ == end_) {
                return false;
            }
            ++cursor_;
        }
        if (cursor_ >= end_) {
            return false;
        }
        text = std::string_view(start, static_cast<size_t>(cursor_ - start));
        ++cursor_;
        return true;
    }

    bool SkipValue() {
        SkipSpace();
        if (cursor_ >= end_) {
            return false;
        }
        std::string_view ignored;
        if (*cursor_ == '"') {
            return String(ignored);
        }
        if (*cursor_ != '{' && *cursor_ != '[') {
            const char* start = cursor_;
            while (cursor_ < end_ && *cursor_ != ',' && *cursor_ != '}' && *cursor_ != ']' &&
                   *cursor_ != ' ' && *cursor_ != '\t' && *cursor_ != '\n' && *cursor_ != '\r') {
                ++cursor_;
            }
            return cursor_ != start;
        }
        int depth = 0;
        do {
            if (*cursor_ == '"') {
                if (!String(ignored)) {
                    return false;
                }
                continue;
            }
            depth += *cursor_ == '{' || *cursor_ == '[' ? 1 : 0;
            depth -= *cursor_ == '}' || *cursor_ == ']' ? 1 : 0;
            ++cursor_;
        } while (depth > 0 && cursor_ < end_);
        return depth == 0;
    }

    // Calls member(key) with the cursor on each member's value; member reads
    // or skips the value.
    template <typename Member>
    bool Object(Member member) {
        if (!At('{')) {
            return false;
        }
        ++cursor_;
        if (At('}')) {
            ++cursor_;
            return true;
        }
        while (true) {
            std::string_view key;
            if (!String(key) || !At(':')) {
                return false;
            }
            ++cursor_;
            if (!member(key)) {
                return false;
            }
            if (At(',')) {
                ++cursor_;
                continue;
            }
            if (At('}')) {
                ++cursor_;
                return true;
            }
            return false;
        }
    }

    template <typename Item>
    bool Array(Item item) {
        if (!At('[')) {
            return false;
        }
        ++cursor_;
        if (At(']')) {
            ++cursor_;
            return true;
        }
        while (true) {
            if (!item()) {
                return false;
            }
            if (At(',')) {
                ++cursor_;
                continue;
            }
            if (At(']')) {
                ++cursor_;
                return true;
            }
            return false;
        }
    }

    bool Nodes(GlbFacts& facts) {
        return Array([this, &facts] {
            if (!At('{')) {
                return SkipValue();
            }
            return Object([this, &facts](std::string_view key) {
                if (key != "extras" || !At('{')) {
                    return SkipValue();
                }
                return Object([this, &facts](std::string_view extrasKey) {
                    if (extrasKey != "gtasa") {
                        return SkipValue();
                    }
                    SkipSpace();
                    const char* start = cursor_;
                    if (!SkipValue()) {
                        return false;
                    }
                    Gtasa(std::string_view(start, static_cast<size_t>(cursor_ - start)), facts);
                    return true;
                });
            });
        });
    }

    // Only a gtasa object that names the root role is parsed.
    static void Gtasa(std::string_view text, GlbFacts& facts) {
        if (text.find(kRootRole) == std::string_view::npos) {
            return;
        }
        core::JsonValue gtasa;
        std::string error;
        if (core::ParseJson(text.data(), text.size(), gtasa, error) &&
            gtasa.StringOr("role", "") == "root") {
            if (facts.roots++ == 0) {
                facts.rootData.assign(text.data(), text.size());
            }
        }
    }

    bool Variants(const char* start, GlbFacts& facts) {
        core::JsonValue extensions;
        std::string error;
        if (!core::ParseJson(start, static_cast<size_t>(cursor_ - start), extensions, error)) {
            return false;
        }
        const core::JsonValue* variants = extensions.Find("KHR_materials_variants");
        const core::JsonValue* list = variants ? variants->Find("variants") : nullptr;
        facts.variants = list ? static_cast<int>(list->Items().size()) : 0;
        return true;
    }

    const char* cursor_;
    const char* end_;
};

}  // namespace

bool ScanGlbJson(const char* json, size_t size, GlbFacts& facts, std::string& error) {
    facts = {};
    if (!Scanner(json, json + size).Document(facts)) {
        facts = {};
        error = "the glb's JSON chunk is not valid JSON";
        return false;
    }
    return true;
}

bool ReadGlbFacts(const std::wstring& path, GlbFacts& facts, std::string& error) {
    std::vector<char> json;
    return ReadJsonChunk(path, json, error) && ScanGlbJson(json.data(), json.size(), facts, error);
}

std::string EncodeGlbFacts(const GlbFacts& facts) {
    return std::to_string(facts.variants) + " " + std::to_string(facts.roots) + "\n" +
           facts.rootData;
}

bool DecodeGlbFacts(const std::string& text, GlbFacts& facts) {
    char* end = nullptr;
    const long variants = std::strtol(text.c_str(), &end, 10);
    const char* rest = end;
    const long roots = std::strtol(rest, &end, 10);
    if (end == rest || *end != '\n' || variants < 0 || roots < 0) {
        return false;
    }
    facts.variants = static_cast<int>(variants);
    facts.roots = static_cast<int>(roots);
    facts.rootData.assign(end + 1);
    return true;
}

bool ParseAssetData(const GlbFacts& facts, core::JsonValue& data, std::string& error) {
    if (facts.roots == 0) {
        error = "no node has role root, so the glb carries no asset data";
        return false;
    }
    if (facts.roots > 1) {
        error = std::to_string(facts.roots) + " nodes have role root";
        return false;
    }
    if (!core::ParseJson(facts.rootData.data(), facts.rootData.size(), data, error) ||
        !data.IsObject()) {
        error = "the root node's extras.gtasa is not an object";
        return false;
    }
    return true;
}

}  // namespace registry
