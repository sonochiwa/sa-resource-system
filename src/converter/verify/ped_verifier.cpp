#include "converter/verify/ped_verifier.h"

#include "converter/convert/colour_space.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/ped_command.h"
#include "converter/convert/ped_converter.h"
#include "converter/convert/ped_data.h"
#include "converter/convert/ped_scene.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_reader.h"
#include "converter/verify/asset_data.h"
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

// The TXD textures no material of the reference samples, in TXD order.
std::vector<const convert::TextureImage*> UnusedTextures(const convert::TextureDictionary& textures,
                                                         const PedState& reference) {
    std::vector<const convert::TextureImage*> unused;
    for (const convert::TextureImage& image : textures.textures) {
        for (const TextureState& texture : reference.model.unusedTextures) {
            if (SameName(texture.name, image.name)) {
                unused.push_back(&image);
            }
        }
    }
    return unused;
}

void CompareData(const convert::PedSource& source,
                 const std::vector<const convert::TextureImage*>& unused,
                 const std::filesystem::path& glbPath, CompareReport& report) {
    std::string expected;
    std::string error;
    if (source.loadedByName) {
        expected = convert::BuildLoadedByNameData(unused);
    } else if (!convert::BuildPedData(source.definition, unused, expected, error)) {
        report.differences.push_back("asset data: " + error);
        return;
    }
    JsonValue data;
    if (!ReadAssetData(glbPath, data, error) || !SameAssetData(data, expected, error)) {
        report.differences.push_back("asset data: " + error +
                                     (source.loadedByName ? "" : " (peds.ide line)"));
    }
    report.summary.push_back("asset data: " + std::string(source.loadedByName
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
    const std::filesystem::path glbPath =
        glbOverride.empty() ? convert::PedGlbPath(outDir, source.model) : glbOverride;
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
    CompareData(source, UnusedTextures(textures, reference), glbPath, report);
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
