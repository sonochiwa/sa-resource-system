#include "converter/verify/cutscene_verifier.h"

#include "converter/convert/colour_space.h"
#include "converter/convert/cutscene_command.h"
#include "converter/convert/cutscene_scene.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_reader.h"
#include "converter/verify/clump_state.h"
#include "converter/verify/engine_compare.h"
#include "converter/verify/ped_compare.h"

#include <cstdio>

namespace verify {

namespace {

bool BuildReference(convert::GameFiles& archive, convert::GameFiles& parents,
                    LibrwSession& session, const convert::TextureDictionary& vehicleTextures,
                    const convert::NamedClumpSource& source,
                    convert::TextureDictionary& textures, convert::SourceModel& model,
                    ClumpState& state, std::vector<std::string>& explanations,
                    std::string& error) {
    std::vector<uint8_t> dff;
    convert::ClumpSkeleton skeleton;
    size_t ownCount = 0;
    if (!archive.ReadImgEntry(source.model + ".dff", dff, error) ||
        !convert::LoadSourceModel(session, dff, model, error) ||
        !convert::ReadClumpSkeleton(model, skeleton, error) ||
        !convert::LoadNamedClumpTextures(archive, parents, session, source, textures, ownCount,
                                         error)) {
        return false;
    }
    BuildClumpReference(model, skeleton, textures, ownCount, vehicleTextures, source.model, state,
                        explanations);
    return true;
}

std::vector<const convert::TextureImage*> LooseTextures(const convert::TextureDictionary& textures,
                                                        const ClumpState& reference) {
    std::vector<const convert::TextureImage*> loose;
    for (const convert::TextureImage& image : textures.textures) {
        for (const TextureState& texture : reference.skinned.model.looseTextures) {
            if (SameName(texture.name, image.name)) {
                loose.push_back(&image);
            }
        }
    }
    return loose;
}

void CompareNodes(const ClumpState& reference, const ClumpState& converted,
                  CompareReport& report) {
    if (reference.nodeFrames.size() != converted.nodeFrames.size()) {
        report.differences.push_back("HAnim: " + std::to_string(reference.nodeFrames.size()) +
                                     " nodes in the DFF, " +
                                     std::to_string(converted.nodeFrames.size()) + " in the glb");
        return;
    }
    for (size_t i = 0; i < reference.nodeFrames.size(); ++i) {
        if (!SameName(reference.nodeFrames[i], converted.nodeFrames[i]) ||
            reference.skinned.boneIds[i] != converted.skinned.boneIds[i]) {
            report.differences.push_back(
                "HAnim node " + std::to_string(i) + ": bone " +
                std::to_string(reference.skinned.boneIds[i]) + " on " +
                reference.nodeFrames[i] + " in the DFF, bone " +
                std::to_string(converted.skinned.boneIds[i]) + " on " +
                converted.nodeFrames[i] + " in the glb");
        }
    }
    report.summary.push_back("HAnim: " + std::to_string(reference.nodeFrames.size()) +
                             " nodes with their frames and bone IDs");
}

void CompareManifest(const std::vector<const convert::TextureImage*>& loose,
                     const std::filesystem::path& path, CompareReport& report) {
    std::vector<uint8_t> bytes;
    std::string error;
    if (!ReadFileBytes(path, bytes, error) ||
        std::string(bytes.begin(), bytes.end()) != convert::BuildNamedClumpManifest(loose)) {
        report.differences.push_back("asset.json differs from the named clump manifest");
    }
    report.summary.push_back("asset.json: clump loaded by name");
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

bool VerifyNamedClump(convert::GameFiles& archive, convert::GameFiles& parents,
                      LibrwSession& session, const convert::TextureDictionary& vehicleTextures,
                      const convert::NamedClumpSource& source,
                      const std::filesystem::path& outDir,
                      const std::filesystem::path& glbOverride) {
    const std::filesystem::path directory = convert::NamedClumpDirectory(outDir, source);
    const std::filesystem::path glbPath =
        glbOverride.empty() ? directory / std::filesystem::u8path(source.model + ".glb")
                            : glbOverride;
    std::printf("verify %s/%s: %s\n", source.directory.c_str(), source.model.c_str(),
                PathToUtf8(glbPath).c_str());
    convert::SourceModel model;
    ClumpState reference;
    ClumpState converted;
    convert::TextureDictionary textures;
    std::vector<std::string> explanations;
    std::vector<std::string> problems;
    gltf::LoadedGlb glb;
    std::string error;
    if (!BuildReference(archive, parents, session, vehicleTextures, source, textures, model,
                        reference, explanations, error) ||
        !glb.Load(glbPath, error) ||
        !BuildClumpGlbState(glb, glbPath, converted, problems, error)) {
        std::printf("  FAILED: %s\n", error.c_str());
        return false;
    }
    CompareReport report = ComparePeds(reference.skinned, converted.skinned);
    report.explained.insert(report.explained.begin(), explanations.begin(), explanations.end());
    CompareNodes(reference, converted, report);
    CompareEngine(model, glbPath, LoaderLayout::kNamedClump, source.model, "", report);
    CompareManifest(LooseTextures(textures, reference), directory / "asset.json", report);
    std::string colourError;
    if (!convert::CheckColourRoundTrip(colourError)) {
        report.differences.push_back("colour space: " + colourError);
    }
    Print(report, problems);
    return report.differences.empty() && problems.empty();
}

bool CompareClumpGlb(const convert::SourceModel& model, const std::string& modelName,
                     const convert::TextureDictionary& textures,
                     const convert::TextureDictionary& vehicleTextures,
                     const std::filesystem::path& glbPath, CompareReport& report,
                     std::vector<std::string>& problems, std::string& error) {
    convert::ClumpSkeleton skeleton;
    gltf::LoadedGlb glb;
    ClumpState reference;
    ClumpState converted;
    std::vector<std::string> explanations;
    if (!convert::ReadClumpSkeleton(model, skeleton, error) || !glb.Load(glbPath, error) ||
        !BuildClumpGlbState(glb, glbPath, converted, problems, error)) {
        return false;
    }
    BuildClumpReference(model, skeleton, textures, textures.textures.size(), vehicleTextures,
                        modelName, reference, explanations);
    report = ComparePeds(reference.skinned, converted.skinned);
    report.explained.insert(report.explained.begin(), explanations.begin(), explanations.end());
    CompareNodes(reference, converted, report);
    CompareEngine(model, glbPath, LoaderLayout::kNamedClump, modelName, "", report);
    return true;
}

bool VerifyCutsceneData(convert::GameFiles& archive, const convert::CutsceneSource& cutscene,
                        const std::filesystem::path& outDir) {
    std::printf("verify %s/%s\n", convert::kCutsceneDataDir, cutscene.name.c_str());
    bool same = true;
    for (const char* extension : {"cut", "dat"}) {
        const bool present = std::string(extension) == "cut" ? cutscene.cut : cutscene.dat;
        if (!present) {
            continue;
        }
        std::vector<uint8_t> original;
        std::vector<uint8_t> copy;
        std::string error;
        const std::filesystem::path path =
            convert::CutsceneDataFile(outDir, cutscene.name, extension);
        if (!archive.ReadImgEntry(cutscene.name + "." + extension, original, error) ||
            !ReadFileBytes(path, copy, error)) {
            std::printf("  FAILED: %s\n", error.c_str());
            return false;
        }
        const bool prefix = copy.size() <= original.size() &&
                            std::equal(copy.begin(), copy.end(), original.begin());
        bool padding = true;
        for (size_t i = copy.size(); prefix && i < original.size(); ++i) {
            padding = padding && original[i] == 0;
        }
        const bool match = prefix && padding;
        std::printf("  %s: %zu bytes, %s\n", extension, copy.size(),
                    match ? "equal to the IMG entry up to its zero padding" : "DIFFERENCE");
        same = same && match;
    }
    return same;
}

int VerifyCutsceneAssets(const convert::AssetOptions& options) {
    std::vector<convert::NamedClumpSource> clumps;
    std::vector<convert::CutsceneSource> cutscenes;
    std::vector<std::string> skipped;
    LibrwSession session;
    std::string error;
    if (!convert::SelectCutsceneSources(options, clumps, cutscenes, skipped, error) ||
        !session.Start(error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    convert::NamedClumpArchives archives;
    convert::TextureDictionary vehicleTextures;
    convert::GameFiles* parents =
        archives.For(options.gameDir, convert::kNamedClumpParentArchive, error);
    if (!parents ||
        !convert::LoadSharedVehicleTextures(*parents, session, vehicleTextures, error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const convert::NamedClumpSource& source : clumps) {
        convert::GameFiles* archive = archives.For(options.gameDir, source.archive, error);
        if (!archive) {
            std::printf("error: %s\n", error.c_str());
            return 1;
        }
        failures += VerifyNamedClump(*archive, *parents, session, vehicleTextures, source,
                                     options.outDir,
                                     options.glbOverride)
                        ? 0
                        : 1;
    }
    convert::GameFiles data;
    if (!cutscenes.empty() && !data.Open(options.gameDir, error, convert::kCutsceneDataArchive)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    for (const convert::CutsceneSource& cutscene : cutscenes) {
        failures += VerifyCutsceneData(data, cutscene, options.outDir) ? 0 : 1;
    }
    std::printf("%zu named model(s) and %zu cutscene(s) verified, %d with differences\n",
                clumps.size(), cutscenes.size(), failures);
    return failures;
}

}
