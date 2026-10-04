#include "converter/verify/ped_verifier.h"

#include "converter/convert/colour_space.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/ped_command.h"
#include "converter/convert/ped_converter.h"
#include "converter/convert/ped_manifest.h"
#include "converter/convert/ped_scene.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_reader.h"
#include "converter/verify/engine_compare.h"
#include "converter/verify/ped_compare.h"
#include "converter/verify/ped_state.h"

#include <cstdio>

namespace verify {

namespace {

bool BuildReference(convert::GameFiles& files, LibrwSession& session,
                    const convert::PedSource& source, convert::TextureDictionary& textures,
                    convert::SourceModel& model, PedState& state,
                    std::vector<std::string>& explanations, std::string& error) {
    std::vector<uint8_t> dff;
    std::vector<uint8_t> txd;
    convert::PedSkeletonFrames skeleton;
    if (!files.ReadImgEntry(source.model + ".dff", dff, error) ||
        !convert::LoadSourceModel(session, dff, model, error) ||
        !convert::ReadPedSkeleton(model, skeleton, error) ||
        !files.ReadImgEntry(source.txd + ".txd", txd, error) ||
        !convert::LoadTextureDictionary(session, txd, source.txd, textures, error)) {
        return false;
    }
    BuildPedReference(model, skeleton, textures, state, explanations);
    return true;
}

// The TXD textures the reference keeps as loose files, in TXD order.
std::vector<const convert::TextureImage*> LooseTextures(const convert::TextureDictionary& textures,
                                                        const PedState& reference) {
    std::vector<const convert::TextureImage*> loose;
    for (const convert::TextureImage& image : textures.textures) {
        for (const TextureState& texture : reference.model.looseTextures) {
            if (SameName(texture.name, image.name)) {
                loose.push_back(&image);
            }
        }
    }
    return loose;
}

void CompareManifest(const convert::PedSource& source,
                     const std::vector<const convert::TextureImage*>& loose,
                     const std::filesystem::path& path, CompareReport& report) {
    std::string expected;
    std::string error;
    if (source.loadedByName) {
        expected = convert::BuildLoadedByNameManifest(loose);
    } else if (!convert::BuildPedManifest(source.definition, loose, expected, error)) {
        report.differences.push_back("asset.json: " + error);
        return;
    }
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(path, bytes, error) ||
        std::string(bytes.begin(), bytes.end()) != expected) {
        report.differences.push_back("asset.json does not match the peds.ide line");
    }
    report.summary.push_back("asset.json: " + std::string(source.loadedByName
                                                              ? "loaded by name"
                                                              : "peds.ide columns"));
}

void Print(const CompareReport& report, const std::vector<std::string>& problems) {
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
}

}

bool VerifyPed(convert::GameFiles& files, LibrwSession& session, const convert::PedSource& source,
               const std::filesystem::path& outDir, const std::filesystem::path& glbOverride) {
    const std::filesystem::path directory = convert::PedDirectory(outDir, source.model);
    const std::filesystem::path glbPath =
        glbOverride.empty() ? directory / std::filesystem::u8path(source.model + ".glb")
                            : glbOverride;
    std::printf("verify %s/%s: %s\n", convert::kPedsDir, source.model.c_str(),
                PathToUtf8(glbPath).c_str());
    convert::SourceModel model;
    PedState reference;
    convert::TextureDictionary textures;
    PedState converted;
    std::vector<std::string> explanations;
    std::vector<std::string> problems;
    gltf::LoadedGlb glb;
    std::string error;
    if (!BuildReference(files, session, source, textures, model, reference, explanations,
                        error) ||
        !glb.Load(glbPath, error) ||
        !BuildPedGlbState(glb, glbPath, converted, problems, error)) {
        std::printf("  FAILED: %s\n", error.c_str());
        return false;
    }
    CompareReport report = ComparePeds(reference, converted);
    CompareEngine(model, glbPath, LoaderLayout::kPed, source.model, "", report);
    report.explained.insert(report.explained.begin(), explanations.begin(), explanations.end());
    CompareManifest(source, LooseTextures(textures, reference), directory / "asset.json", report);
    std::string colourError;
    if (!convert::CheckColourRoundTrip(colourError)) {
        report.differences.push_back("colour space: " + colourError);
    }
    Print(report, problems);
    return report.differences.empty() && problems.empty();
}

int VerifyPedAssets(const convert::AssetOptions& options) {
    convert::GameFiles files;
    LibrwSession session;
    std::vector<convert::PedSource> selected;
    std::vector<std::string> skipped;
    std::string error;
    if (!files.Open(options.gameDir, error) ||
        !convert::SelectPedSources(files, options, selected, skipped, error) ||
        !session.Start(error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const convert::PedSource& source : selected) {
        if (!VerifyPed(files, session, source, options.outDir, options.glbOverride)) {
            ++failures;
        }
    }
    std::printf("%zu ped(s) verified, %d with differences\n", selected.size(), failures);
    return failures;
}

}
