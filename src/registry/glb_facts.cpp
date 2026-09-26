#include "registry/glb_facts.h"

#include "core/json.h"

#include <windows.h>

#include <cstdint>
#include <cstdlib>
#include <vector>

namespace registry {
namespace {

constexpr uint32_t kGlbMagic = 0x46546C67;
constexpr uint32_t kJsonChunk = 0x4E4F534A;
// A JSON chunk larger than this is not a model the engine can load.
constexpr uint32_t kMaxJsonChunk = 64u << 20;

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

}  // namespace

bool ReadGlbFacts(const std::wstring& path, GlbFacts& facts, std::string& error) {
    std::vector<char> json;
    if (!ReadJsonChunk(path, json, error)) {
        return false;
    }
    core::JsonValue root;
    if (!core::ParseJson(json.data(), json.size(), root, error)) {
        return false;
    }
    facts = {};
    const core::JsonValue* extensions = root.Find("extensions");
    const core::JsonValue* variants =
        extensions ? extensions->Find("KHR_materials_variants") : nullptr;
    const core::JsonValue* list = variants ? variants->Find("variants") : nullptr;
    facts.variants = list ? static_cast<int>(list->Items().size()) : 0;
    return true;
}

std::string EncodeGlbFacts(const GlbFacts& facts) {
    return std::to_string(facts.variants);
}

bool DecodeGlbFacts(const std::string& text, GlbFacts& facts) {
    char* end = nullptr;
    const long variants = std::strtol(text.c_str(), &end, 10);
    if (end == text.c_str() || variants < 0) {
        return false;
    }
    facts.variants = static_cast<int>(variants);
    return true;
}

}  // namespace registry
