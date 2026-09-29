#include "ui/set_dictionary.h"

#include "cook/cook_store.h"
#include "cook/cooked_file.h"
#include "core/file.h"
#include "core/log.h"
#include "game/rw_types.h"
#include "texture/native_txd.h"
#include "texture/texture_cache.h"
#include "vfs/logical_path.h"

#include <windows.h>

#include <iterator>
#include <string>

namespace ui {
namespace {

// asset.schema.json textureSettings after the defaults are applied.
struct Settings {
    std::string compression = "auto";
    bool mipmaps = false;
    std::string filter = "linear";
    std::string wrapU = "repeat";
    std::string wrapV = "repeat";
};

void Apply(const core::JsonValue* entry, Settings& settings) {
    if (!entry || !entry->IsObject()) {
        return;
    }
    settings.compression = entry->StringOr("compression", settings.compression.c_str());
    settings.mipmaps = entry->BoolOr("mipmaps", settings.mipmaps);
    settings.filter = entry->StringOr("filter", settings.filter.c_str());
    settings.wrapU = entry->StringOr("wrapU", settings.wrapU.c_str());
    settings.wrapV = entry->StringOr("wrapV", settings.wrapV.c_str());
}

uint32_t Address(const std::string& wrap) {
    if (wrap == "mirror") {
        return game::kAddressMirror;
    }
    return wrap == "clamp" ? game::kAddressClamp : game::kAddressWrap;
}

// nearest and linear take the mip mode the raster allows; the other names
// are the RW filter modes 3-6 (format.md 3.8).
uint32_t FilterAddressing(const Settings& settings) {
    static const char* const kMipModes[] = {"mipNearest", "mipLinear", "linearMipNearest",
                                            "linearMipLinear"};
    uint32_t filter = 0;
    if (settings.filter == "nearest") {
        filter = settings.mipmaps ? game::kFilterMipNearest : game::kFilterNearest;
    } else {
        filter = settings.mipmaps ? game::kFilterLinearMipLinear : game::kFilterLinear;
    }
    for (uint32_t i = 0; i < std::size(kMipModes); ++i) {
        filter = settings.filter == kMipModes[i] ? game::kFilterMipNearest + i : filter;
    }
    return filter | Address(settings.wrapU) << 8 | Address(settings.wrapV) << 12;
}

}  // namespace

std::vector<uint8_t> BuildSetDictionary(const TextureSet& set) {
    LARGE_INTEGER start = {};
    QueryPerformanceCounter(&start);
    Settings defaults;
    Apply(set.manifest.Find("defaults"), defaults);
    const core::JsonValue* entries = set.manifest.Find("textures");
    std::vector<texture::NativeTexture> textures;
    texture::CacheCounters counters;
    for (const TextureFile& file : set.files) {
        Settings settings = defaults;
        Apply(entries ? entries->Find(file.name.c_str()) : nullptr, settings);
        std::vector<uint8_t> bytes;
        std::vector<uint8_t> dds;
        const bool hasDds = !file.ddsPath.empty() && core::ReadWholeFile(file.ddsPath, dds);
        texture::NativeTexture native;
        if (!core::ReadWholeFile(file.path, bytes) ||
            !texture::BuildRaster(bytes, hasDds ? &dds : nullptr, settings.compression,
                                  settings.mipmaps, native, counters)) {
            core::Log("ui: %s/%s.png cannot be read or decoded; skipped", set.path.c_str(),
                      file.name.c_str());
            continue;
        }
        native.name = file.name;
        native.filterAddressing = FilterAddressing(settings);
        textures.push_back(std::move(native));
    }
    if (textures.empty() && !set.files.empty()) {
        return {};
    }
    LARGE_INTEGER end = {};
    LARGE_INTEGER frequency = {};
    QueryPerformanceCounter(&end);
    QueryPerformanceFrequency(&frequency);
    core::Log("ui: %s (%s): %u textures, %d from their DDS, %d from the cache, %d compressed, "
              "%d uncompressed, %.1f ms",
              set.path.c_str(), set.layerName.c_str(), static_cast<unsigned>(textures.size()),
              counters.carried, counters.hits, counters.encoded, counters.uncompressed,
              1000.0 * static_cast<double>(end.QuadPart - start.QuadPart) /
                  static_cast<double>(frequency.QuadPart));
    return texture::WriteTxd(textures);
}

std::string SetCookName(const TextureSet& set) {
    return vfs::PathKey(set.path) + ".txd";
}

uint64_t SetCookStamp(const TextureSet& set) {
    cook::Stamp stamp("texture set");
    stamp.Add(set.path).Add(set.layerName).Add(set.manifestText);
    for (const TextureFile& file : set.files) {
        stamp.Add(file.name).Add(file.size).Add(file.writeTime).Add(file.ddsSize).Add(
            file.ddsWriteTime);
    }
    return stamp.Value();
}

bool ReadSetDictionary(const TextureSet& set, std::vector<uint8_t>& bytes,
                       size_t& payloadOffset) {
    const std::string name = SetCookName(set);
    const uint64_t stamp = SetCookStamp(set);
    cook::CookedView view;
    if (cook::Load(name, stamp, bytes) && cook::ReadCooked(bytes.data(), bytes.size(), view)) {
        payloadOffset = view.payloadOffset;
        return true;
    }
    bytes = BuildSetDictionary(set);
    payloadOffset = 0;
    if (bytes.empty()) {
        return false;
    }
    cook::Save(name, stamp, cook::WriteCooked(cook::Kind::kTextureDictionary, {}, bytes));
    return true;
}

}  // namespace ui
