#include "converter/convert/anim_command.h"

#include "converter/convert/anim_library.h"
#include "converter/convert/anim_skeleton.h"
#include "converter/file_io.h"
#include "converter/verify/anim_verifier.h"

#include <cstdio>

namespace convert {

bool SelectAnimationSources(const AnimationFiles& files, const AssetOptions& options,
                            std::vector<const AnimationSource*>& selected, std::string& error) {
    if (!options.assetsGiven || options.allAnimations) {
        for (const AnimationSource& source : files.Sources()) {
            selected.push_back(&source);
        }
        return true;
    }
    for (const std::string& name : options.animations) {
        const AnimationSource* source = files.Find(name);
        if (source == nullptr) {
            error = "the game has no animation file " + name + ".ifp";
            return false;
        }
        selected.push_back(source);
    }
    return true;
}

int ConvertAnimationAssets(const AssetOptions& options) {
    AnimationFiles files;
    GameFiles gameFiles;
    PedSkeleton skeleton;
    std::vector<const AnimationSource*> selected;
    std::string error;
    if (!files.Open(options.gameDir, error) || !gameFiles.Open(options.gameDir, error) ||
        !LoadPedSkeleton(gameFiles, skeleton, error) ||
        !SelectAnimationSources(files, options, selected, error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    size_t clips = 0;
    KeyAdjustments totals;
    verify::AnimationTotals verified;
    for (const AnimationSource* source : selected) {
        AnimationConversion result;
        error.clear();
        if (!ConvertAnimationLibrary(files, skeleton, *source, options.outDir, result, error)) {
            std::printf("%s/%s: FAILED: %s\n", kAnimationsDir, source->name.c_str(),
                        error.c_str());
            ++failures;
            continue;
        }
        std::printf("%s/%s: %s (%zu clips, %zu channels, %zu keys)\n", kAnimationsDir,
                    source->name.c_str(), PathToUtf8(result.glb).c_str(), result.clips,
                    result.channels, result.adjustments.keys);
        for (const std::string& note : result.notes) {
            std::printf("  note: %s\n", note.c_str());
        }
        clips += result.clips;
        totals.keys += result.adjustments.keys;
        totals.storedTimes += result.adjustments.storedTimes;
        totals.storedRotations += result.adjustments.storedRotations;
        totals.storedTranslations += result.adjustments.storedTranslations;
        if (options.verify &&
            !verify::VerifyAnimationLibrary(files, *source, options.outDir, {}, verified)) {
            ++failures;
        }
    }
    if (options.verify) {
        verify::PrintAnimationTotals(verified);
    }
    std::printf("%zu animation librar%s, %d failed: %zu clips, %zu keys; kept in extras: %zu "
                "times, %zu rotations, %zu translations\n",
                selected.size(), selected.size() == 1 ? "y" : "ies", failures, clips, totals.keys,
                totals.storedTimes, totals.storedRotations, totals.storedTranslations);
    return failures;
}

}
