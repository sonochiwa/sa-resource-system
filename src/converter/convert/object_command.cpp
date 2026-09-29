#include "converter/convert/object_command.h"

#include "converter/convert/colour_space.h"
#include "converter/convert/object_converter.h"
#include "converter/convert/object_manifest.h"
#include "converter/verify/object_verifier.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <set>

namespace convert {
namespace {

int Fail(const std::string& message) {
    // The librw session redirects stderr to capture its messages.
    std::printf("error: %s\n", message.c_str());
    return 1;
}

// True when the options name single models rather than whole categories.
bool NamesModels(const AssetOptions& options) {
    return !options.objects.empty() || !options.weapons.empty() || !options.upgrades.empty();
}

bool IsSelected(const AssetOptions& options, const ModelDefinition& definition) {
    if (!options.assetsGiven) {
        return true;
    }
    if (IsUpgradePart(definition) &&
        (options.allUpgrades || std::find(options.upgrades.begin(), options.upgrades.end(),
                                          definition.lower) != options.upgrades.end())) {
        return true;
    }
    const bool weapon = definition.kind == ObjectKind::Weapon;
    const std::vector<std::string>& names = weapon ? options.weapons : options.objects;
    return (weapon ? options.allWeapons : options.allObjects) ||
           std::find(names.begin(), names.end(), definition.lower) != names.end();
}

// FNV-1a of the TXD name: every model of a dictionary and every shared
// texture of it land in the same shard, so shards never write one file twice.
uint32_t ShardOf(const std::string& txd, uint32_t shards) {
    uint32_t hash = 2166136261u;
    for (const char c : txd) {
        hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
    }
    return hash % shards;
}

std::vector<const ModelDefinition*> SelectModels(const ObjectContext& context,
                                                 const AssetOptions& options) {
    std::vector<const ModelDefinition*> selected;
    for (const ModelDefinition* definition : context.models) {
        if (IsSelected(options, *definition) &&
            ShardOf(definition->txd, options.shards) == options.shard) {
            selected.push_back(definition);
        }
    }
    std::stable_sort(selected.begin(), selected.end(),
                     [](const ModelDefinition* a, const ModelDefinition* b) {
                         return a->txd < b->txd;
                     });
    return selected;
}

// Dictionaries whose shared textures this run writes: for single models those
// the models use; else those of the shard that any selected model of any
// shard uses, since a model may take textures from a parent dictionary that
// hashes to another shard.
std::vector<std::string> SharedDictionaries(const ObjectContext& context,
                                            const AssetOptions& options,
                                            const std::vector<const ModelDefinition*>& selected) {
    std::set<std::string> dictionaries;
    const bool everyModel = !NamesModels(options);
    std::vector<const ModelDefinition*> users;
    for (const ModelDefinition* definition : context.models) {
        if (IsSelected(options, *definition)) {
            users.push_back(definition);
        }
    }
    for (const ModelDefinition* definition : everyModel ? users : selected) {
        for (const std::string& name : context.references.at(definition->id)) {
            const ObjectTextures::Resolved* resolved =
                context.textures.Resolve(context.catalog, *definition, name);
            if (resolved != nullptr && context.textures.IsShared(*resolved) &&
                (!everyModel || ShardOf(resolved->txd, options.shards) == options.shard)) {
                dictionaries.insert(resolved->txd);
            }
        }
    }
    return std::vector<std::string>(dictionaries.begin(), dictionaries.end());
}

void PrintVerification(const verify::ObjectVerification& verification) {
    std::string colourError;
    const bool colours = CheckColourRoundTrip(colourError);
    std::printf("verification: %zu differences, %zu explained, %zu loader problems; sRGB round "
                "trip of all 256 bytes: %s\n",
                verification.differences, verification.explained, verification.problems,
                colours ? "exact" : colourError.c_str());
}

void PrintContext(const ObjectContext& context, ULONGLONG elapsed) {
    std::printf("catalog: %zu definitions, %zu models in scope, %zu without a DFF\n",
                context.catalog.Definitions().size(), context.models.size(),
                context.withoutDff.size());
    for (const ModelDefinition* definition : context.withoutDff) {
        std::printf("  no DFF: %s %d %s\n", ObjectKindName(definition->kind), definition->id,
                    definition->name.c_str());
    }
    std::printf("skinned clumps: %zu\n", context.skinned.size());
    for (const ModelDefinition* definition : context.skinned) {
        std::printf("  skinned: %s %d %s\n", ObjectKindName(definition->kind), definition->id,
                    definition->name.c_str());
    }
    std::printf("collision: %zu COL entries, %zu name no model\n", context.collisions.Entries(),
                context.collisions.Unbound());
    std::printf("IPL: %zu text and %zu stream placements, %zu LOD links out of range\n",
                context.lods.TextInstances(), context.lods.StreamInstances(),
                context.lods.BrokenLinks());
    std::printf("context ready in %llu ms\n", elapsed);
}

}

int ConvertObjectAssets(const AssetOptions& options) {
    const ULONGLONG start = GetTickCount64();
    ObjectContext context;
    std::string error;
    if (!OpenObjectContext(options.gameDir, options.outDir, context, error)) {
        return Fail(error);
    }
    PrintContext(context, GetTickCount64() - start);
    const std::vector<const ModelDefinition*> selected = SelectModels(context, options);
    size_t sharedWritten = 0;
    for (const std::string& txd : SharedDictionaries(context, options, selected)) {
        if (!WriteSharedTextures(context, txd, sharedWritten, error)) {
            return Fail(txd + ": " + error);
        }
    }
    std::printf("shared textures written: %zu\n", sharedWritten);
    verify::ObjectVerification verification;
    int failures = 0;
    size_t embedded = 0;
    size_t shared = 0;
    size_t loose = 0;
    for (const ModelDefinition* definition : selected) {
        ObjectConversion result;
        error.clear();
        const std::string path = ObjectAssetPath(*definition);
        if (!ConvertObject(context, *definition, result, error)) {
            std::printf("%s: FAILED: %s\n", path.c_str(), error.c_str());
            ++failures;
            continue;
        }
        embedded += result.embeddedTextures;
        shared += result.sharedTextures;
        loose += result.looseTextures;
        std::printf("%s: %d, %zu embedded and %zu shared textures\n", path.c_str(), definition->id,
                    result.embeddedTextures, result.sharedTextures);
        for (const std::string& note : result.notes) {
            std::printf("  note: %s\n", note.c_str());
        }
        if (options.verify &&
            !verify::VerifyObject(context, *definition, {}, NamesModels(options), verification)) {
            ++failures;
        }
    }
    std::printf("%zu model(s), %d failed; textures: %zu embedded, %zu shared references, "
                "%zu shared files, %zu HUD files; %llu ms\n",
                selected.size(), failures, embedded, shared, sharedWritten, loose,
                GetTickCount64() - start);
    if (options.verify) {
        PrintVerification(verification);
    }
    return failures;
}

int VerifyObjectAssets(const AssetOptions& options) {
    const ULONGLONG start = GetTickCount64();
    ObjectContext context;
    std::string error;
    if (!OpenObjectContext(options.gameDir, options.outDir, context, error)) {
        return Fail(error);
    }
    const std::vector<const ModelDefinition*> selected = SelectModels(context, options);
    verify::ObjectVerification verification;
    int failures = 0;
    for (const ModelDefinition* definition : selected) {
        if (!verify::VerifyObject(context, *definition, options.glbOverride, NamesModels(options),
                                  verification)) {
            ++failures;
        }
    }
    std::printf("%zu model(s) verified, %d with differences; %llu ms\n", selected.size(),
                failures, GetTickCount64() - start);
    PrintVerification(verification);
    return failures;
}

}
