#include "ui/set_dictionary.h"

#include "core/file.h"
#include "core/log.h"
#include "native/native_file.h"
#include "native/native_store.h"
#include "texture/native_txd.h"
#include "texture/texture_cache.h"
#include "texture/texture_settings.h"
#include "vfs/logical_path.h"

#include <windows.h>

#include <string>

namespace ui {
namespace {

// gtasa-extras.schema.json textureSettings after the defaults are applied.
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
    settings.filter = texture::SettingText(entry->Find("filter"), settings.filter);
    settings.wrapU = texture::SettingText(entry->Find("wrapU"), settings.wrapU);
    settings.wrapV = texture::SettingText(entry->Find("wrapV"), settings.wrapV);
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
        native.filterAddressing = texture::SettingsFilterAddressing(
            settings.filter, settings.wrapU, settings.wrapV, settings.mipmaps);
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

std::string SetNativeName(const TextureSet& set) {
    return vfs::PathKey(set.path) + ".txd";
}

uint64_t SetNativeStamp(const TextureSet& set) {
    native::Stamp stamp("texture set");
    stamp.Add(set.path).Add(set.layerName).Add(set.manifestText);
    for (const TextureFile& file : set.files) {
        stamp.Add(file.name).Add(file.size).Add(file.writeTime).Add(file.ddsSize).Add(
            file.ddsWriteTime);
    }
    return stamp.Value();
}

bool ReadSetDictionary(const TextureSet& set, std::vector<uint8_t>& bytes,
                       size_t& payloadOffset) {
    const std::string name = SetNativeName(set);
    const uint64_t stamp = SetNativeStamp(set);
    native::FileView view;
    if (native::Load(name, stamp, bytes) &&
        native::ReadNativeFile(bytes.data(), bytes.size(), view)) {
        payloadOffset = view.payloadOffset;
        return true;
    }
    bytes = BuildSetDictionary(set);
    payloadOffset = 0;
    if (bytes.empty()) {
        return false;
    }
    native::Save(name, stamp, native::WriteNativeFile(native::Kind::kTextureDictionary, {}, bytes));
    return true;
}

}  // namespace ui
