#include "vfs/manifest.h"

#include "core/file.h"
#include "core/json.h"
#include "core/log.h"
#include "core/module.h"

#include <cmath>
#include <vector>

namespace vfs {
namespace {

constexpr double kSupportedFormatVersion = 1.0;
constexpr double kMaxModelId = 19999.0;

}  // namespace

bool ReadManifest(const std::wstring& path, Manifest& manifest) {
    std::vector<uint8_t> bytes;
    if (!core::ReadWholeFile(path, bytes)) {
        return false;
    }

    core::JsonValue root;
    std::string error;
    if (!core::ParseJson(reinterpret_cast<const char*>(bytes.data()), bytes.size(), root,
                         error) ||
        !root.IsObject()) {
        core::Log("%s: %s", core::Narrow(path).c_str(), error.c_str());
        return false;
    }
    if (root.NumberOr("formatVersion", 0.0) != kSupportedFormatVersion) {
        core::Log("%s: formatVersion is not 1", core::Narrow(path).c_str());
        return false;
    }

    manifest.type = root.StringOr("type", "");
    manifest.vehicleType = root.StringOr("vehicleType", "");
    const double legacyId = root.NumberOr("legacyId", -1.0);
    if (legacyId >= 0.0 && legacyId <= kMaxModelId && std::floor(legacyId) == legacyId) {
        manifest.legacyId = static_cast<int32_t>(legacyId);
    }
    if (manifest.type.empty()) {
        core::Log("%s: no type", core::Narrow(path).c_str());
        return false;
    }
    return true;
}

}  // namespace vfs
