#include "converter/convert/ped_command.h"

#include "converter/convert/ped_converter.h"
#include "converter/file_io.h"
#include "converter/librw_session.h"
#include "converter/verify/ped_verifier.h"

#include <cstdio>

namespace convert {

bool SelectPedSources(GameFiles& files, const AssetOptions& options,
                      std::vector<PedSource>& selected, std::vector<std::string>& skipped,
                      std::string& error) {
    std::vector<PedSource> all;
    if (!ListPedSources(files, options.gameDir, all, skipped, error)) {
        return false;
    }
    if (!options.assetsGiven || options.allPeds) {
        selected = all;
        return true;
    }
    skipped.clear();
    for (const std::string& name : options.peds) {
        bool found = false;
        for (const PedSource& source : all) {
            if (source.model == name) {
                selected.push_back(source);
                found = true;
            }
        }
        if (!found) {
            error = "no ped " + name + " (peds.ide line with a DFF, or a special character DFF)";
            return false;
        }
    }
    return true;
}

int ConvertPedAssets(const AssetOptions& options) {
    GameFiles files;
    LibrwSession session;
    std::vector<PedSource> selected;
    std::vector<std::string> skipped;
    std::string error;
    if (!files.Open(options.gameDir, error) ||
        !SelectPedSources(files, options, selected, skipped, error) || !session.Start(error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    for (const std::string& line : skipped) {
        std::printf("peds: skipped %s\n", line.c_str());
    }
    int failures = 0;
    size_t loadedByName = 0;
    for (const PedSource& source : selected) {
        PedConversion result;
        error.clear();
        if (!ConvertPed(files, session, source, options.outDir, result, error)) {
            std::printf("%s/%s: FAILED: %s\n", kPedsDir, source.model.c_str(), error.c_str());
            ++failures;
            continue;
        }
        loadedByName += source.loadedByName ? 1 : 0;
        std::printf("%s/%s: %s%s\n", kPedsDir, source.model.c_str(),
                    PathToUtf8(result.glb).c_str(), source.loadedByName ? " (loaded by name)" : "");
        for (const std::string& texture : result.looseTextures) {
            std::printf("  note: texture %s is sampled by no material; written as %s.png\n",
                        texture.c_str(), texture.c_str());
        }
        for (const std::string& note : result.notes) {
            std::printf("  note: %s\n", note.c_str());
        }
        if (options.verify && !verify::VerifyPed(files, session, source, options.outDir, {})) {
            ++failures;
        }
    }
    std::printf("%zu ped(s), %zu loaded by name, %zu skipped, %d failed\n", selected.size(),
                loadedByName, skipped.size(), failures);
    return failures;
}

}
