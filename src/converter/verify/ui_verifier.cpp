#include "converter/verify/ui_verifier.h"

#include "converter/ascii_text.h"
#include "converter/convert/texture_dds.h"
#include "converter/convert/ui_command.h"
#include "converter/convert/ui_texture_set.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/json_reader.h"
#include "texture/cache_key.h"
#include "texture/dds_file.h"

#include <cstdio>
#include <iterator>
#include <map>
#include <system_error>

namespace verify {

namespace {

constexpr uint32_t kFilterNearest = 1;
constexpr uint32_t kFilterLinear = 2;
constexpr uint32_t kFilterMipNearest = 3;
constexpr uint32_t kFilterLinearMipLinear = 6;
constexpr uint32_t kAddressWrap = 1;
constexpr uint32_t kAddressClamp = 3;
constexpr uint32_t kAddressBorder = 4;
constexpr uint32_t kPlatformDirect3D8 = 8;

// textureSettings as the loader resolves them: built-in defaults, then the
// manifest's defaults, then the texture's own entry.
struct Settings {
    std::string compression = "auto";
    bool mipmaps = false;
    std::string filter = "linear";
    std::string wrapU = "repeat";
    std::string wrapV = "repeat";
};

void Apply(const JsonValue* entry, Settings& settings) {
    if (entry == nullptr) {
        return;
    }
    settings.compression = entry->StringOr("compression", settings.compression);
    settings.mipmaps = entry->BoolOr("mipmaps", settings.mipmaps);
    settings.filter = entry->StringOr("filter", settings.filter);
    settings.wrapU = entry->StringOr("wrapU", settings.wrapU);
    settings.wrapV = entry->StringOr("wrapV", settings.wrapV);
}

uint32_t Address(const std::string& wrap) {
    return wrap == "mirror" ? 2 : wrap == "clamp" ? kAddressClamp : kAddressWrap;
}

// nearest and linear take the mip mode the raster allows; the other names
// are the RW filter modes 3-6 (format.md 3.8).
uint32_t LoaderFilterAddressing(const Settings& settings, bool mipLevels) {
    static const char* const kExplicit[] = {"mipNearest", "mipLinear", "linearMipNearest",
                                            "linearMipLinear"};
    uint32_t filter = mipLevels ? kFilterLinearMipLinear : kFilterLinear;
    if (settings.filter == "nearest") {
        filter = mipLevels ? kFilterMipNearest : kFilterNearest;
    }
    for (uint32_t i = 0; i < std::size(kExplicit); ++i) {
        filter = settings.filter == kExplicit[i] ? kFilterMipNearest + i : filter;
    }
    return filter | Address(settings.wrapU) << 8 | Address(settings.wrapV) << 12;
}

size_t FullChain(uint32_t width, uint32_t height) {
    size_t levels = 1;
    for (; width > 1 || height > 1; ++levels) {
        width = width > 1 ? width / 2 : 1;
        height = height > 1 ? height / 2 : 1;
    }
    return levels;
}

struct Outcome {
    std::vector<std::string> explained;
    std::vector<std::string> differences;
};

bool SameTexels(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, bool alpha) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if ((alpha || i % 4 != 3) && a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

// The loader's raster of a block-compressed hint with an empty texture cache:
// the DDS next to the PNG must stand for it and hold the vanilla blocks and
// levels (format.md 13.1).
void CompareBlocks(const convert::TextureImage& vanilla, const std::filesystem::path& file,
                   const std::vector<uint8_t>& png, const std::string& compression,
                   const Settings& settings, Outcome& outcome) {
    texture::BlockImage original;
    if (!convert::NativeBlockImage(vanilla, original)) {
        outcome.differences.push_back("compression " + compression + " on a " +
                                      vanilla.rasterFormat + " raster");
        return;
    }
    std::filesystem::path path = file;
    path.replace_extension(".dds");
    std::vector<uint8_t> bytes;
    std::string error;
    texture::BlockImage carried;
    if (!ReadFileBytes(path, bytes, error)) {
        outcome.differences.push_back("no DDS next to the PNG; the loader would compress it");
        return;
    }
    const texture::DdsFit fit =
        texture::FitDds(bytes, png, texture::ContentHash(png.data(), png.size()), original.format,
                        settings.mipmaps, carried);
    if (fit != texture::DdsFit::kUsable) {
        outcome.differences.push_back(std::string("the DDS is not used: ") +
                                      texture::DdsFitReason(fit));
    } else if (carried.alpha != original.alpha || carried.levels != original.levels) {
        outcome.differences.push_back("the DDS differs from the vanilla blocks");
    }
}

// The loader's raster of compression none: 8888 with alpha, 888 without,
// the PNG as level 0 and, with mipmaps, levels box-filtered from it.
void CompareUncompressed(const convert::TextureImage& vanilla, const Settings& settings,
                         Outcome& outcome) {
    const std::string format = vanilla.hasAlpha ? "A8R8G8B8" : "X8R8G8B8";
    if (vanilla.rasterFormat != format) {
        outcome.explained.push_back(vanilla.rasterFormat + " stored as " + format);
    }
    const size_t vanillaLevels = vanilla.hasNative ? vanilla.native.levels.size() : 1;
    const size_t levels = settings.mipmaps ? FullChain(vanilla.width, vanilla.height) : 1;
    if (vanillaLevels > 1 && levels == vanillaLevels) {
        outcome.explained.push_back(std::to_string(levels) + " mip levels rebuilt from the PNG");
    } else if (vanillaLevels != levels) {
        outcome.differences.push_back(std::to_string(vanillaLevels) + " mip levels, loader " +
                                      std::to_string(levels));
    }
}

// Filter and addressing values textureSettings cannot name: RW address 0
// (none) and 4 (border) load as repeat and clamp, filter 0 as linear, and
// point or linear filtering on a raster with mip levels as the mip mode.
void CompareSampling(const convert::TextureImage& vanilla, uint32_t loader, bool mipLevels,
                     Outcome& outcome) {
    const uint32_t original = vanilla.filterAddressing & 0xFFFF;
    if (original == loader) {
        return;
    }
    const uint32_t filter = original & 0xFF;
    const bool filterMapped =
        filter == (loader & 0xFF) || filter == 0 ||
        (mipLevels && (filter == kFilterNearest || filter == kFilterLinear));
    bool addressMapped = true;
    for (int shift : {8, 12}) {
        const uint32_t address = original >> shift & 0xF;
        const uint32_t loaded = loader >> shift & 0xF;
        addressMapped = addressMapped &&
                        (address == loaded || (address == 0 && loaded == kAddressWrap) ||
                         (address == kAddressBorder && loaded == kAddressClamp));
    }
    const std::string values = FormatHex(original, 4) + " loads as " + FormatHex(loader, 4);
    if (filterMapped && addressMapped) {
        outcome.explained.push_back("filter/addressing " + values);
    } else {
        outcome.differences.push_back("filter/addressing " + values);
    }
}

void CompareTexture(const convert::TextureImage& vanilla, const std::filesystem::path& file,
                    const Settings& settings, Outcome& outcome) {
    std::vector<uint8_t> png;
    std::vector<uint8_t> rgba;
    uint32_t width = 0;
    uint32_t height = 0;
    bool alpha = false;
    std::string error;
    if (!ReadFileBytes(file, png, error) ||
        !convert::DecodePng(png, width, height, rgba, alpha, error)) {
        outcome.differences.push_back(error);
        return;
    }
    if (width != vanilla.width || height != vanilla.height) {
        outcome.differences.push_back("size " + std::to_string(width) + "x" +
                                      std::to_string(height));
        return;
    }
    if (alpha != vanilla.hasAlpha) {
        outcome.differences.push_back(alpha ? "PNG has alpha" : "PNG lacks alpha");
    }
    if (!SameTexels(rgba, vanilla.rgba, vanilla.hasAlpha)) {
        outcome.differences.push_back("texels differ");
    }
    std::string compression = settings.compression;
    if (compression == "auto") {
        compression = alpha ? "bc3" : "bc1";
    }
    const bool blocks = compression == "bc1" || compression == "bc2" || compression == "bc3";
    // The loader takes a DDS before it checks for whole 4x4 blocks.
    texture::BlockImage original;
    const bool dxt = convert::NativeBlockImage(vanilla, original);
    if (blocks && (dxt || (width % 4 == 0 && height % 4 == 0))) {
        CompareBlocks(vanilla, file, png, compression, settings, outcome);
    } else {
        if (blocks) {
            outcome.explained.push_back(vanilla.rasterFormat + " " + std::to_string(width) + "x" +
                                        std::to_string(height) +
                                        " is not made of 4x4 blocks; loaded uncompressed");
        }
        CompareUncompressed(vanilla, settings, outcome);
    }
    CompareSampling(vanilla, LoaderFilterAddressing(settings, settings.mipmaps), settings.mipmaps,
                    outcome);
}

bool ReadManifest(const std::filesystem::path& directory, JsonValue& manifest,
                  std::string& error) {
    std::vector<uint8_t> text;
    if (!ReadFileBytes(directory / "asset.json", text, error) ||
        !ParseJson(std::string(text.begin(), text.end()), manifest, error)) {
        return false;
    }
    if (!manifest.IsObject() || manifest.StringOr("type", "") != "textureSet" ||
        manifest.NumberOr("formatVersion", 0.0) != 1.0) {
        error = "asset.json is not a textureSet manifest of formatVersion 1";
        return false;
    }
    return true;
}

// Why the game's Direct3D 9 TXD reader fails on the dictionary (vanilla
// autotest: misc.txd, generic/wheels.txd, txd/outro.txd stay unloaded):
// Direct3D 8 natives, or a PAL8 raster the device cannot create. Empty when
// it loads.
std::string UnreadableReason(const convert::TextureDictionary& dictionary) {
    for (const convert::TextureImage& texture : dictionary.textures) {
        if (texture.hasNative && texture.native.platform == kPlatformDirect3D8) {
            return "Direct3D 8 native textures";
        }
        if (texture.rasterFormat == "P8") {
            return "PAL8 raster " + texture.name;
        }
    }
    return std::string();
}

// PNG files of the folder by lower-case texture name.
std::map<std::string, std::filesystem::path> ListPngs(const std::filesystem::path& directory) {
    std::map<std::string, std::filesystem::path> pngs;
    std::error_code code;
    for (const auto& entry : std::filesystem::directory_iterator(directory, code)) {
        if (ToLowerAscii(PathToUtf8(entry.path().extension())) == ".png") {
            pngs.emplace(ToLowerAscii(PathToUtf8(entry.path().stem())), entry.path());
        }
    }
    return pngs;
}

}

bool VerifyTextureSet(convert::GameFiles& files, LibrwSession& session,
                      const convert::TextureSetSource& source,
                      const std::filesystem::path& outDir) {
    const std::filesystem::path directory = outDir /
                                            std::filesystem::u8path(convert::kBaseContentDir) /
                                            std::filesystem::u8path(source.folder);
    std::vector<uint8_t> bytes;
    convert::TextureDictionary dictionary;
    JsonValue manifest;
    std::string error;
    if (!convert::ReadTextureSetSource(files, source, bytes, error) ||
        !convert::LoadTextureDictionary(session, bytes, source.name, dictionary, error) ||
        !ReadManifest(directory, manifest, error)) {
        std::printf("  verify %s: FAILED: %s\n", source.folder.c_str(), error.c_str());
        return false;
    }
    std::vector<std::string> differences;
    if (ToLowerAscii(manifest.StringOr("legacyTxd", "")) != ToLowerAscii(source.legacyTxd)) {
        differences.push_back("legacyTxd is not " + source.legacyTxd);
    }
    Settings defaults;
    Apply(manifest.Find("defaults"), defaults);
    const JsonValue* entries = manifest.Find("textures");
    std::map<std::string, std::filesystem::path> pngs = ListPngs(directory);
    size_t identical = 0;
    size_t explained = 0;
    std::vector<std::string> explanations;
    for (const convert::TextureImage* texture : convert::FoundTextures(dictionary)) {
        const auto png = pngs.find(ToLowerAscii(texture->name));
        if (png == pngs.end() || PathToUtf8(png->second.stem()) != texture->name) {
            differences.push_back(texture->name + ": no PNG of that name");
            continue;
        }
        Settings settings = defaults;
        Apply(entries != nullptr ? entries->Find(texture->name) : nullptr, settings);
        Outcome outcome;
        CompareTexture(*texture, png->second, settings, outcome);
        pngs.erase(png);
        for (const std::string& difference : outcome.differences) {
            differences.push_back(texture->name + ": " + difference);
        }
        for (const std::string& explanation : outcome.explained) {
            explanations.push_back(texture->name + ": " + explanation);
        }
        if (outcome.differences.empty()) {
            ++(outcome.explained.empty() ? identical : explained);
        }
    }
    for (const auto& [name, path] : pngs) {
        differences.push_back(PathToUtf8(path.filename()) + ": not in the vanilla dictionary");
    }
    std::printf("  verify %s: %zu identical, %zu explained, %zu differences\n",
                source.folder.c_str(), identical, explained, differences.size());
    const std::string unreadable = UnreadableReason(dictionary);
    if (!unreadable.empty()) {
        std::printf("    note: the game cannot load the vanilla TXD (%s); the folder loads\n",
                    unreadable.c_str());
    }
    for (const std::string& explanation : explanations) {
        std::printf("    explained: %s\n", explanation.c_str());
    }
    for (const std::string& difference : differences) {
        std::printf("    DIFFERENCE: %s\n", difference.c_str());
    }
    return differences.empty();
}

int VerifyTextureSetAssets(const convert::AssetOptions& options) {
    convert::GameFiles files;
    LibrwSession session;
    std::vector<convert::TextureSetSource> sources;
    std::vector<const convert::TextureSetSource*> selected;
    std::string error;
    if (!files.Open(options.gameDir, error) ||
        !convert::ListTextureSetSources(options.gameDir, files, sources, error) ||
        !convert::SelectTextureSets(sources, options, selected, error) || !session.Start(error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const convert::TextureSetSource* source : selected) {
        failures += VerifyTextureSet(files, session, *source, options.outDir) ? 0 : 1;
    }
    std::printf("%zu texture set(s) verified, %d with differences\n", selected.size(), failures);
    return failures;
}

}
