#include "converter/convert/ui_texture_set.h"

#include "converter/ascii_text.h"
#include "converter/convert/loose_textures.h"
#include "converter/convert/texture_cache_seed.h"
#include "converter/convert/texture_hints.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/json_writer.h"

#include <array>
#include <iterator>
#include <map>
#include <system_error>

namespace convert {

namespace {

constexpr int kFormatVersion = 1;
constexpr const char* kSettingKeys[] = {"compression", "rasterFormat", "mipmaps",
                                        "filter",      "wrapU",        "wrapV"};
constexpr size_t kSettingCount = std::size(kSettingKeys);
constexpr size_t kMipmapsSetting = 2;

using Settings = std::array<std::string, kSettingCount>;

// textureSettings of one texture, from its TXD entry: the vanilla raster
// format, its mip levels, filter and addressing.
Settings SettingsOf(const TextureImage& texture) {
    const uint32_t filterAddressing = texture.filterAddressing;
    const bool mipmaps = texture.hasNative && texture.native.levels.size() > 1;
    return {HintCompression(texture.rasterFormat), HintRasterFormat(texture.rasterFormat),
            mipmaps ? "true" : "false", FilterSettingName(filterAddressing & 0xFF),
            WrapSettingName(filterAddressing >> 8 & 0xF),
            WrapSettingName(filterAddressing >> 12 & 0xF)};
}

// Per key the value most textures share; ties go to the value met first.
Settings CommonSettings(const std::vector<Settings>& all) {
    Settings common;
    for (size_t key = 0; key < kSettingCount; ++key) {
        std::map<std::string, size_t> counts;
        size_t best = 0;
        for (const Settings& settings : all) {
            const size_t count = ++counts[settings[key]];
            if (count > best) {
                best = count;
                common[key] = settings[key];
            }
        }
    }
    return common;
}

void WriteSetting(JsonWriter& json, size_t key, const std::string& value) {
    if (key == kMipmapsSetting) {
        json.BoolField(kSettingKeys[key], value == "true");
    } else {
        json.StringField(kSettingKeys[key], value);
    }
}

std::string Manifest(const TextureSetSource& source,
                     const std::vector<const TextureImage*>& textures) {
    std::vector<Settings> all;
    for (const TextureImage* texture : textures) {
        all.push_back(SettingsOf(*texture));
    }
    const Settings defaults = CommonSettings(all);
    JsonWriter json;
    json.BeginObject();
    json.IntField("formatVersion", kFormatVersion);
    json.StringField("type", "textureSet");
    json.StringField("legacyTxd", source.legacyTxd);
    // A dictionary without textures (splash3.txd) has no settings to share.
    if (!textures.empty()) {
        json.BeginObjectField("defaults");
        for (size_t key = 0; key < kSettingCount; ++key) {
            WriteSetting(json, key, defaults[key]);
        }
        json.EndObject();
    }
    bool anyOverride = false;
    for (size_t i = 0; i < textures.size(); ++i) {
        if (all[i] == defaults) {
            continue;
        }
        if (!anyOverride) {
            json.BeginObjectField("textures");
            anyOverride = true;
        }
        json.BeginObjectField(textures[i]->name);
        for (size_t key = 0; key < kSettingCount; ++key) {
            if (all[i][key] != defaults[key]) {
                WriteSetting(json, key, all[i][key]);
            }
        }
        json.EndObject();
    }
    if (anyOverride) {
        json.EndObject();
    }
    json.EndObject();
    return json.Text() + "\n";
}

// A converted folder is rewritten whole, so textures of an earlier run that
// the dictionary no longer holds do not linger.
bool ClearFolder(const std::filesystem::path& directory, std::string& error) {
    std::error_code code;
    std::filesystem::create_directories(directory, code);
    if (code) {
        error = "cannot create " + PathToUtf8(directory) + ": " + code.message();
        return false;
    }
    for (const auto& entry : std::filesystem::directory_iterator(directory, code)) {
        const std::string extension = ToLowerAscii(PathToUtf8(entry.path().extension()));
        if (entry.is_regular_file(code) && extension == ".png") {
            std::filesystem::remove(entry.path(), code);
        }
    }
    if (code) {
        error = "cannot clear " + PathToUtf8(directory) + ": " + code.message();
        return false;
    }
    return true;
}

}

std::vector<const TextureImage*> FoundTextures(const TextureDictionary& dictionary) {
    std::vector<const TextureImage*> found;
    std::map<std::string, size_t> byName;
    for (const TextureImage& texture : dictionary.textures) {
        const auto [slot, inserted] = byName.emplace(ToLowerAscii(texture.name), found.size());
        if (inserted) {
            found.push_back(&texture);
        } else {
            found[slot->second] = &texture;
        }
    }
    return found;
}

bool WriteTextureSet(const TextureSetSource& source, const TextureDictionary& dictionary,
                     const std::filesystem::path& outDir, TextureSetConversion& result,
                     std::string& error) {
    const std::vector<const TextureImage*> textures = FoundTextures(dictionary);
    if (textures.size() != dictionary.textures.size()) {
        result.notes.push_back(std::to_string(dictionary.textures.size() - textures.size()) +
                               " textures hidden by a later texture of the same name");
    }
    result.directory = outDir / std::filesystem::u8path(kBaseContentDir) /
                       std::filesystem::u8path(source.folder);
    const std::filesystem::path cache = outDir / kTextureCacheDir;
    if (!ClearFolder(result.directory, error)) {
        return false;
    }
    for (const TextureImage* texture : textures) {
        std::vector<uint8_t> png;
        if (!EncodePng(*texture, png, error) ||
            !WriteFileBytes(result.directory / std::filesystem::u8path(texture->name + ".png"),
                            png.data(), png.size(), error) ||
            !SeedTextureCache(*texture, png, cache, error)) {
            return false;
        }
    }
    result.textures = textures.size();
    return WriteFileText(result.directory / "asset.json", Manifest(source, textures), error);
}

}
