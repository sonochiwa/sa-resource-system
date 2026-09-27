#include "converter/convert/cutscene_command.h"

#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/librw_session.h"
#include "converter/verify/cutscene_verifier.h"

#include <cstdio>

namespace convert {

namespace {

int ConvertClumps(const AssetOptions& options, const std::vector<NamedClumpSource>& clumps) {
    if (clumps.empty()) {
        return 0;
    }
    LibrwSession session;
    NamedClumpArchives archives;
    TextureDictionary vehicleTextures;
    std::string error;
    GameFiles* parents = archives.For(options.gameDir, kNamedClumpParentArchive, error);
    if (!parents || !session.Start(error) ||
        !LoadSharedVehicleTextures(*parents, session, vehicleTextures, error) ||
        !WriteSharedVehicleTextures(vehicleTextures, options.outDir, error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const NamedClumpSource& source : clumps) {
        NamedClumpConversion result;
        error.clear();
        GameFiles* archive = archives.For(options.gameDir, source.archive, error);
        if (!archive || !ConvertNamedClump(*archive, *parents, session, vehicleTextures, source,
                                           options.outDir, result, error)) {
            std::printf("%s/%s: FAILED: %s\n", source.directory.c_str(), source.model.c_str(),
                        error.c_str());
            ++failures;
            continue;
        }
        std::printf("%s/%s: %s (loaded by name)\n", source.directory.c_str(),
                    source.model.c_str(), PathToUtf8(result.glb).c_str());
        for (const std::string& texture : result.looseTextures) {
            std::printf("  note: texture %s is sampled by no material; written as %s.png\n",
                        texture.c_str(), texture.c_str());
        }
        for (const std::string& note : result.notes) {
            std::printf("  note: %s\n", note.c_str());
        }
        if (options.verify &&
            !verify::VerifyNamedClump(*archive, *parents, session, vehicleTextures, source,
                                      options.outDir, {})) {
            ++failures;
        }
    }
    return failures;
}

int ConvertData(const AssetOptions& options, const std::vector<CutsceneSource>& cutscenes) {
    GameFiles archive;
    std::string error;
    if (!cutscenes.empty() && !archive.Open(options.gameDir, error, kCutsceneDataArchive)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const CutsceneSource& cutscene : cutscenes) {
        std::vector<std::string> written;
        if (!ConvertCutsceneData(archive, cutscene, options.outDir, written, error)) {
            std::printf("%s/%s: FAILED: %s\n", kCutsceneDataDir, cutscene.name.c_str(),
                        error.c_str());
            ++failures;
            continue;
        }
        const std::string animation = cutscene.ifp ? "library anims/" + cutscene.name : "none";
        std::printf("%s/%s: %zu data files; animation %s\n", kCutsceneDataDir,
                    cutscene.name.c_str(), written.size(), animation.c_str());
        if (options.verify && !verify::VerifyCutsceneData(archive, cutscene, options.outDir)) {
            ++failures;
        }
    }
    return failures;
}

}

bool SelectCutsceneSources(const AssetOptions& options, std::vector<NamedClumpSource>& clumps,
                           std::vector<CutsceneSource>& cutscenes,
                           std::vector<std::string>& skipped, std::string& error) {
    std::vector<NamedClumpSource> allClumps;
    std::vector<CutsceneSource> allCutscenes;
    if (!ListNamedClumps(options.gameDir, allClumps, skipped, error) ||
        !ListCutscenes(options.gameDir, allCutscenes, error)) {
        return false;
    }
    if (!options.assetsGiven || options.allCutscenes) {
        clumps = allClumps;
        cutscenes = allCutscenes;
        return true;
    }
    skipped.clear();
    for (const std::string& name : options.cutscenes) {
        bool found = false;
        for (const NamedClumpSource& source : allClumps) {
            if (source.model == name) {
                clumps.push_back(source);
                found = true;
            }
        }
        for (const CutsceneSource& cutscene : allCutscenes) {
            if (cutscene.name == name) {
                cutscenes.push_back(cutscene);
                found = true;
            }
        }
        if (!found) {
            error = "no cutscene model or cutscene " + name;
            return false;
        }
    }
    return true;
}

int ConvertCutsceneAssets(const AssetOptions& options) {
    std::vector<NamedClumpSource> clumps;
    std::vector<CutsceneSource> cutscenes;
    std::vector<std::string> skipped;
    std::string error;
    if (!SelectCutsceneSources(options, clumps, cutscenes, skipped, error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    for (const std::string& line : skipped) {
        std::printf("cutscenes: note: %s\n", line.c_str());
    }
    const int failures = ConvertClumps(options, clumps) + ConvertData(options, cutscenes);
    std::printf("%zu named model(s), %zu cutscene(s), %d failed\n", clumps.size(),
                cutscenes.size(), failures);
    return failures;
}

}
