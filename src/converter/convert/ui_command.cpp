#include "converter/convert/ui_command.h"

#include "converter/ascii_text.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/ui_texture_set.h"
#include "converter/librw_session.h"
#include "converter/verify/ui_verifier.h"

#include <cstdio>

namespace convert {

bool SelectTextureSets(const std::vector<TextureSetSource>& sources, const AssetOptions& options,
                       std::vector<const TextureSetSource*>& selected, std::string& error) {
    if (!options.assetsGiven || options.allTextureSets) {
        for (const TextureSetSource& source : sources) {
            selected.push_back(&source);
        }
        return true;
    }
    for (const std::string& name : options.textureSets) {
        const TextureSetSource* found = nullptr;
        for (const TextureSetSource& source : sources) {
            found = ToLowerAscii(source.name) == name ? &source : found;
        }
        if (found == nullptr) {
            error = "the game has no model-less texture dictionary for " + name;
            return false;
        }
        selected.push_back(found);
    }
    return true;
}

int ConvertTextureSetAssets(const AssetOptions& options) {
    GameFiles files;
    LibrwSession session;
    std::vector<TextureSetSource> sources;
    std::vector<const TextureSetSource*> selected;
    std::string error;
    if (!files.Open(options.gameDir, error) ||
        !ListTextureSetSources(options.gameDir, files, sources, error) ||
        !SelectTextureSets(sources, options, selected, error) || !session.Start(error)) {
        // The librw session redirects stderr to capture its messages.
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    size_t textures = 0;
    for (const TextureSetSource* source : selected) {
        std::vector<uint8_t> bytes;
        TextureDictionary dictionary;
        TextureSetConversion result;
        error.clear();
        if (!ReadTextureSetSource(files, *source, bytes, error) ||
            !LoadTextureDictionary(session, bytes, source->name, dictionary, error) ||
            !WriteTextureSet(*source, dictionary, options.outDir, result, error)) {
            std::printf("%s: FAILED: %s\n", source->folder.c_str(), error.c_str());
            ++failures;
            continue;
        }
        std::printf("%s: %zu textures from %s\n", source->folder.c_str(), result.textures,
                    source->legacyTxd.c_str());
        for (const std::string& note : result.notes) {
            std::printf("  note: %s\n", note.c_str());
        }
        textures += result.textures;
        if (options.verify && !verify::VerifyTextureSet(files, session, *source, options.outDir)) {
            ++failures;
        }
    }
    std::printf("%zu texture set(s), %zu textures, %d failed\n", selected.size(), textures,
                failures);
    return failures;
}

}
