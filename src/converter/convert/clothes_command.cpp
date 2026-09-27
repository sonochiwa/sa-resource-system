#include "converter/convert/clothes_command.h"

#include "converter/convert/clothes_converter.h"
#include "converter/file_io.h"
#include "converter/librw_session.h"
#include "converter/verify/clothes_verifier.h"

#include <algorithm>
#include <cstdio>

namespace convert {

namespace {

bool Contains(const std::vector<std::string>& names, const std::string& name) {
    return std::find(names.begin(), names.end(), name) != names.end();
}

void PrintNotes(const std::vector<std::string>& notes) {
    for (const std::string& note : notes) {
        std::printf("  note: %s\n", note.c_str());
    }
}

}

bool SelectClothes(const ClothesArchive& archive, const AssetOptions& options,
                   ClothesSelection& selection, std::string& error) {
    if (!options.assetsGiven || options.allClothes) {
        selection.items = archive.Models();
        selection.textures = archive.Textures();
        return true;
    }
    for (const std::string& name : options.clothes) {
        const bool item = Contains(archive.Models(), name);
        const bool texture = Contains(archive.Textures(), name);
        if (!item && !texture) {
            error = "player.img has no item or texture " + name;
            return false;
        }
        if (item) {
            selection.items.push_back(name);
        }
        if (texture) {
            selection.textures.push_back(name);
        }
    }
    return true;
}

int ConvertClothesAssets(const AssetOptions& options) {
    ClothesArchive archive;
    LibrwSession session;
    std::map<std::string, ClothesUse> uses;
    ClothesSelection selection;
    std::string error;
    if (!archive.Open(options.gameDir, error) || !ReadClothesUses(options.gameDir, uses, error) ||
        !SelectClothes(archive, options, selection, error) || !session.Start(error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const std::string& item : selection.items) {
        ClothesConversion result;
        error.clear();
        if (!ConvertClothesItem(archive, session, item, uses[item], options.outDir, result,
                                error)) {
            std::printf("%s/%s: FAILED: %s\n", kClothesModelsDir, item.c_str(), error.c_str());
            ++failures;
            continue;
        }
        std::printf("%s/%s: %s\n", kClothesModelsDir, item.c_str(),
                    PathToUtf8(result.glb).c_str());
        PrintNotes(result.notes);
        if (options.verify && !verify::VerifyClothesItem(archive, session, item, uses[item],
                                                          options.outDir, {})) {
            ++failures;
        }
    }
    for (const std::string& name : selection.textures) {
        ClothesConversion result;
        error.clear();
        if (!ConvertClothesTexture(archive, session, name, options.outDir, result, error)) {
            std::printf("%s/%s: FAILED: %s\n", kClothesTexturesDir, name.c_str(), error.c_str());
            ++failures;
            continue;
        }
        std::printf("%s/%s.png\n", kClothesTexturesDir, name.c_str());
        PrintNotes(result.notes);
        if (options.verify &&
            !verify::VerifyClothesTexture(archive, session, name, options.outDir)) {
            ++failures;
        }
    }
    std::printf("%zu clothes item(s), %zu texture(s), %d failed\n", selection.items.size(),
                selection.textures.size(), failures);
    return failures;
}

}
