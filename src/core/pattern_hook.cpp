#include "core/pattern_hook.h"

#include "core/log.h"
#include "core/patch.h"

#include "MinHook.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace core {
namespace {

// Parses one alternative; -1 stands for a wildcard byte.
std::vector<int> ParseAlternative(const std::string& text) {
    std::vector<int> bytes;
    size_t position = 0;
    while (position < text.size()) {
        while (position < text.size() && text[position] == ' ') {
            ++position;
        }
        if (position + 2 > text.size()) {
            break;
        }
        const std::string token = text.substr(position, 2);
        bytes.push_back(token == "??" ? -1 : static_cast<int>(std::strtol(token.c_str(), nullptr,
                                                                            16)));
        position += 2;
    }
    return bytes;
}

bool Matches(uintptr_t address, const std::vector<int>& bytes) {
    if (bytes.empty() || !IsReadable(address, bytes.size())) {
        return false;
    }
    const auto* image = reinterpret_cast<const uint8_t*>(address);
    for (size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] >= 0 && image[i] != bytes[i]) {
            return false;
        }
    }
    return true;
}

std::string HexDump(uintptr_t address, size_t count) {
    std::string text;
    const auto* image = reinterpret_cast<const uint8_t*>(address);
    for (size_t i = 0; i < count && IsReadable(address + i, 1); ++i) {
        char byte[4];
        std::snprintf(byte, sizeof(byte), " %02X", image[i]);
        text += byte;
    }
    return text;
}

}  // namespace

bool VerifyPattern(const PatternSite& site) {
    const std::string pattern = site.pattern;
    size_t start = 0;
    size_t alternative = 0;
    while (start <= pattern.size()) {
        const size_t bar = pattern.find('|', start);
        const size_t end = bar == std::string::npos ? pattern.size() : bar;
        if (Matches(site.address, ParseAlternative(pattern.substr(start, end - start)))) {
            Log("%s @ 0x%06X: bytes match (form %u)", site.name,
                static_cast<unsigned>(site.address), static_cast<unsigned>(alternative));
            return true;
        }
        if (bar == std::string::npos) {
            break;
        }
        start = bar + 1;
        ++alternative;
    }
    Log("%s @ 0x%06X: bytes differ, found%s", site.name, static_cast<unsigned>(site.address),
        HexDump(site.address, 8).c_str());
    return false;
}

bool CreatePatternHook(const PatternSite& site, void* detour, void** original) {
    if (!VerifyPattern(site)) {
        return false;
    }
    void* target = reinterpret_cast<void*>(site.address);
    MH_STATUS status = MH_CreateHook(target, detour, original);
    if (status == MH_OK) {
        status = MH_QueueEnableHook(target);
        if (status != MH_OK) {
            MH_RemoveHook(target);
        }
    }
    if (status != MH_OK) {
        Log("hook %s failed: %s", site.name, MH_StatusToString(status));
        *original = nullptr;
        return false;
    }
    return true;
}

void RemovePatternHook(const PatternSite& site) {
    MH_RemoveHook(reinterpret_cast<void*>(site.address));
}

}  // namespace core
