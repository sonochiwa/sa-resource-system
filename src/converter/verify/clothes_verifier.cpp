#include "converter/verify/clothes_verifier.h"

#include "converter/ascii_text.h"
#include "converter/convert/clothes_command.h"
#include "converter/convert/clothes_converter.h"
#include "converter/convert/clothes_scene.h"
#include "converter/file_io.h"
#include "converter/verify/clothes_compare.h"
#include "converter/verify/clothes_glb.h"

#include <algorithm>
#include <cstdio>

namespace verify {

namespace {

using Report = ClothesReport;

// Filter and addressing the loader gives clothes textures: point, wrap, wrap.
constexpr uint32_t kClothesTextureFilter = 0x1101;
constexpr uint32_t kFormatA8R8G8B8 = 21;
constexpr uint32_t kFormatX8R8G8B8 = 22;

void CompareManifest(const convert::ClothesUse& use, const std::filesystem::path& path,
                     Report& report) {
    std::vector<uint8_t> bytes;
    std::string error;
    if (!ReadFileBytes(path, bytes, error) ||
        std::string(bytes.begin(), bytes.end()) != convert::BuildClothesManifest(use)) {
        report.differences.push_back("asset.json does not match shopping.dat and clothes.dat");
    } else {
        report.summary.push_back("asset.json: clothing, shopping.dat and clothes.dat uses");
    }
}

bool Print(const Report& report, const std::vector<std::string>& problems) {
    for (const std::string& line : report.summary) {
        std::printf("  %s\n", line.c_str());
    }
    for (const std::string& problem : problems) {
        std::printf("  loader problem: %s\n", problem.c_str());
    }
    for (const std::string& line : report.explained) {
        std::printf("  explained: %s\n", line.c_str());
    }
    for (const std::string& difference : report.differences) {
        std::printf("  DIFFERENCE: %s\n", difference.c_str());
    }
    std::printf("  differences: %zu, explained: %zu, loader problems: %zu\n",
                report.differences.size(), report.explained.size(), problems.size());
    return report.differences.empty() && problems.empty();
}

void CompareTexels(const formats::NativeTexture& native, const std::vector<uint8_t>& rgba,
                   bool alpha, Report& report) {
    const std::vector<uint8_t>& level = native.levels.front();
    size_t different = 0;
    size_t unusedAlpha = 0;
    for (size_t i = 0; i + 3 < level.size() && i + 3 < rgba.size(); i += 4) {
        const bool same = level[i] == rgba[i + 2] && level[i + 1] == rgba[i + 1] &&
                          level[i + 2] == rgba[i] && (!alpha || level[i + 3] == rgba[i + 3]);
        different += same ? 0 : 1;
        unusedAlpha += !alpha && level[i + 3] != 255 ? 1 : 0;
    }
    if (level.size() != rgba.size()) {
        report.differences.push_back("the PNG holds " + std::to_string(rgba.size() / 4) +
                                     " pixels, the raster " + std::to_string(level.size() / 4));
    }
    if (different > 0) {
        report.differences.push_back(std::to_string(different) + " pixels differ");
    }
    if (unusedAlpha > 0) {
        report.differences.push_back(std::to_string(unusedAlpha) +
                                     " pixels of the X8R8G8B8 raster have an X byte other than "
                                     "255, which the loader writes and the builder tests");
    }
}

}

bool VerifyClothesItem(convert::ClothesArchive& archive, LibrwSession& session,
                       const std::string& item, const convert::ClothesUse& use,
                       const std::filesystem::path& outDir,
                       const std::filesystem::path& glbOverride) {
    const std::filesystem::path directory = convert::ClothesItemDirectory(outDir, item);
    const std::filesystem::path glbPath =
        glbOverride.empty() ? directory / std::filesystem::u8path(item + ".glb") : glbOverride;
    std::printf("verify %s/%s: %s\n", convert::kClothesModelsDir, item.c_str(),
                PathToUtf8(glbPath).c_str());
    std::vector<uint8_t> dff;
    convert::ClothesModel vanilla;
    ClothesGlb glb;
    std::vector<std::string> problems;
    std::string error;
    if (!archive.Read(item + ".dff", dff, error) ||
        !convert::LoadClothesModel(session, dff, vanilla, error) ||
        !ReadClothesGlb(glbPath, glb, problems, error)) {
        std::printf("  FAILED: %s\n", error.c_str());
        return false;
    }
    Report report;
    if (problems.empty()) {
        CompareClothes(vanilla, glb, report);
    }
    CompareManifest(use, directory / "asset.json", report);
    return Print(report, problems);
}

// One texture of the dictionary against its PNG, as the loader builds it.
void CompareTexture(const convert::TextureImage& texture, const std::filesystem::path& path,
                    Report& report) {
    std::vector<uint8_t> png;
    std::vector<uint8_t> rgba;
    uint32_t width = 0;
    uint32_t height = 0;
    bool alpha = false;
    std::string error;
    const std::string label = "texture " + texture.name;
    if (!ReadFileBytes(path, png, error) ||
        !convert::DecodePng(png, width, height, rgba, alpha, error)) {
        report.differences.push_back(label + ": " + error);
        return;
    }
    const formats::NativeTexture& native = texture.native;
    if (!texture.hasNative || native.levels.empty() || native.depth != 32 ||
        (native.direct3dFormat != kFormatA8R8G8B8 && native.direct3dFormat != kFormatX8R8G8B8)) {
        report.differences.push_back(label + ": the raster is not 32-bit A8R8G8B8 or X8R8G8B8, "
                                     "the only formats the loader builds for clothes");
        return;
    }
    if ((native.direct3dFormat == kFormatA8R8G8B8) != alpha) {
        report.differences.push_back(label + ": the PNG's alpha channel does not match the raster");
    }
    if (width != native.width || height != native.height) {
        report.differences.push_back(label + ": the PNG is " + std::to_string(width) + "x" +
                                     std::to_string(height));
    }
    const size_t before = report.differences.size();
    CompareTexels(native, rgba, alpha, report);
    for (size_t i = before; i < report.differences.size(); ++i) {
        report.differences[i] = label + ": " + report.differences[i];
    }
    if (native.levels.size() != 1) {
        report.explained.push_back(label + ": the raster has " +
                                   std::to_string(native.levels.size()) +
                                   " levels; the loader builds one, the builder reads level 0");
    }
    if (native.filterAddressing != kClothesTextureFilter) {
        report.explained.push_back(label + ": filter and addressing differ from the loader's "
                                   "0x1101; the builder's copies set their own");
    }
    report.summary.push_back(label + ": " + std::to_string(width) + "x" + std::to_string(height) +
                             " " + (alpha ? "A8R8G8B8" : "X8R8G8B8"));
}

bool VerifyClothesTexture(convert::ClothesArchive& archive, LibrwSession& session,
                          const std::string& name, const std::filesystem::path& outDir) {
    const std::filesystem::path directory = convert::ClothesTextureDirectory(outDir, name);
    std::printf("verify %s/%s: %s\n", convert::kClothesTexturesDir, name.c_str(),
                PathToUtf8(directory).c_str());
    convert::TextureDictionary dictionary;
    std::string error;
    if (!convert::ReadClothesTexture(archive, session, name, dictionary, error)) {
        std::printf("  FAILED: %s\n", error.c_str());
        return false;
    }
    Report report;
    std::vector<std::string> names;
    for (const convert::TextureImage& texture : dictionary.textures) {
        CompareTexture(texture,
                       directory / std::filesystem::u8path(texture.name + ".png"), report);
        names.push_back(ToLowerAscii(texture.name));
    }
    size_t files = 0;
    std::error_code code;
    for (const auto& entry : std::filesystem::directory_iterator(directory, code)) {
        files += entry.path().extension() == ".png" ? 1 : 0;
    }
    if (files != dictionary.textures.size()) {
        report.differences.push_back(std::to_string(files) + " PNG files for " +
                                     std::to_string(dictionary.textures.size()) + " textures");
    }
    std::vector<std::string> sorted = names;
    std::sort(sorted.begin(), sorted.end());
    if (sorted != names) {
        report.explained.push_back("the dictionary's texture order differs from name order, "
                                   "in which the loader adds them; the builder reads these by "
                                   "name");
    }
    return Print(report, {});
}
int VerifyClothesAssets(const convert::AssetOptions& options) {
    convert::ClothesArchive archive;
    LibrwSession session;
    std::map<std::string, convert::ClothesUse> uses;
    convert::ClothesSelection selection;
    std::string error;
    if (!archive.Open(options.gameDir, error) ||
        !convert::ReadClothesUses(options.gameDir, uses, error) ||
        !convert::SelectClothes(archive, options, selection, error) || !session.Start(error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const std::string& item : selection.items) {
        failures += VerifyClothesItem(archive, session, item, uses[item], options.outDir,
                                      options.glbOverride)
                        ? 0
                        : 1;
    }
    if (options.glbOverride.empty()) {
        for (const std::string& name : selection.textures) {
            failures += VerifyClothesTexture(archive, session, name, options.outDir) ? 0 : 1;
        }
    }
    std::printf("%zu clothes item(s) and %zu texture(s) verified, %d with differences\n",
                selection.items.size(), options.glbOverride.empty() ? selection.textures.size() : 0,
                failures);
    return failures;
}

}
