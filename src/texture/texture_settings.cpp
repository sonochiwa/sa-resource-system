#include "texture/texture_settings.h"

#include "game/texture_types.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cwctype>
#include <iterator>

namespace texture {
namespace {

// rwTEXTUREFILTERMODE 0-6 and rwTEXTUREADDRESSMODE 0-4 by name; nearest and
// linear are read with the raster's mip levels instead.
constexpr const char* kFilterNames[] = {"none",       "nearest",   "linear",
                                        "mipNearest", "mipLinear", "linearMipNearest",
                                        "linearMipLinear"};
constexpr const char* kWrapNames[] = {"none", "repeat", "mirror", "clamp", "border"};

bool IsNumber(const std::string& text) {
    return !text.empty() && std::isdigit(static_cast<unsigned char>(text.front()));
}

template <size_t Count>
uint32_t Mode(const std::string& text, const char* const (&names)[Count], uint32_t fallback) {
    if (IsNumber(text)) {
        return static_cast<uint32_t>(std::strtoul(text.c_str(), nullptr, 10));
    }
    for (size_t i = 0; i < Count; ++i) {
        if (text == names[i]) {
            return static_cast<uint32_t>(i);
        }
    }
    return fallback;
}

// Whether the file is "<name>.png", the name compared without regard to case.
bool IsPngOf(const std::wstring& file, const std::string& name) {
    if (file.size() != name.size() + 4) {
        return false;
    }
    for (size_t i = 0; i < name.size(); ++i) {
        const auto letter = static_cast<wint_t>(std::tolower(static_cast<unsigned char>(name[i])));
        if (std::towlower(file[i]) != letter) {
            return false;
        }
    }
    return true;
}

}  // namespace

std::string SettingText(const core::JsonValue* value, const std::string& fallback) {
    if (value && value->IsNumber()) {
        return std::to_string(static_cast<uint32_t>(value->AsNumber(0.0)));
    }
    return value && value->IsString() ? value->AsString("") : fallback;
}

uint32_t SettingsFilterAddressing(const std::string& filter, const std::string& wrapU,
                                  const std::string& wrapV, bool mipmaps) {
    uint32_t mode = Mode(filter, kFilterNames, game::kFilterLinear);
    if (!IsNumber(filter) && mode == game::kFilterNearest && mipmaps) {
        mode = game::kFilterMipNearest;
    } else if (!IsNumber(filter) && mode == game::kFilterLinear && mipmaps) {
        mode = game::kFilterLinearMipLinear;
    }
    const uint32_t u = Mode(wrapU, kWrapNames, game::kAddressWrap);
    const uint32_t v = Mode(wrapV, kWrapNames, game::kAddressWrap);
    return (mode & 0xFF) | (u & 0xF) << 8 | (v & 0xF) << 12;
}

std::vector<std::wstring> LoosePngOrder(std::vector<std::wstring> files,
                                        const std::vector<std::string>& listed) {
    std::sort(files.begin(), files.end(), [](const std::wstring& a, const std::wstring& b) {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    });
    std::vector<std::wstring> ordered;
    for (const std::string& name : listed) {
        const auto found = std::find_if(files.begin(), files.end(), [&](const std::wstring& f) {
            return IsPngOf(f, name);
        });
        if (found != files.end()) {
            ordered.push_back(*found);
            files.erase(found);
        }
    }
    ordered.insert(ordered.end(), files.begin(), files.end());
    return ordered;
}

}  // namespace texture
