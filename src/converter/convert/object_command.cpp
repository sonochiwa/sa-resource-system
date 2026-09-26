#include "converter/convert/object_command.h"

#include "converter/ascii_text.h"
#include "converter/convert/colour_space.h"
#include "converter/convert/object_converter.h"
#include "converter/convert/object_manifest.h"
#include "converter/file_io.h"
#include "converter/verify/object_verifier.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace {

struct ObjectOptions {
    std::filesystem::path gameDir;
    std::filesystem::path outDir;
    uint32_t shard = 0;
    uint32_t shards = 1;
    std::set<std::string> models;
    bool verify = false;
    std::filesystem::path glbOverride;
};

int Fail(const std::string& message) {
    // The librw session redirects stderr to capture its messages.
    std::printf("error: %s\n", message.c_str());
    return 1;
}

bool ParseShard(const std::string& text, ObjectOptions& options) {
    const size_t slash = text.find('/');
    if (slash == std::string::npos) {
        return false;
    }
    options.shard = static_cast<uint32_t>(std::strtoul(text.c_str(), nullptr, 10));
    options.shards = static_cast<uint32_t>(std::strtoul(text.c_str() + slash + 1, nullptr, 10));
    return options.shards > 0 && options.shard < options.shards;
}

bool ParseOptions(const std::vector<std::wstring>& args, bool converting, ObjectOptions& options,
                  std::string& error) {
    if (args.size() < 2) {
        error = "missing <gameDir> <outDir>";
        return false;
    }
    options.gameDir = args[0];
    options.outDir = args[1];
    for (size_t i = 2; i < args.size(); ++i) {
        const std::wstring& option = args[i];
        const bool hasValue = i + 1 < args.size();
        if (option == L"--shard" && hasValue) {
            if (!ParseShard(PathToUtf8(args[++i]), options)) {
                error = "--shard needs <i>/<n> with i < n";
                return false;
            }
        } else if (option == L"--model" && hasValue) {
            options.models.insert(ToLowerAscii(PathToUtf8(args[++i])));
        } else if (option == L"--verify" && converting) {
            options.verify = true;
        } else if (option == L"--glb" && !converting && hasValue) {
            options.glbOverride = args[++i];
        } else {
            error = "unknown or incomplete option '" + PathToUtf8(option) + "'";
            return false;
        }
    }
    if (!options.glbOverride.empty() && options.models.size() != 1) {
        error = "--glb needs exactly one --model";
        return false;
    }
    return true;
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

std::vector<const convert::ModelDefinition*> SelectModels(const convert::ObjectContext& context,
                                                          const ObjectOptions& options) {
    std::vector<const convert::ModelDefinition*> selected;
    for (const convert::ModelDefinition* definition : context.models) {
        const bool listed = options.models.empty() || options.models.count(definition->lower) != 0;
        if (listed && ShardOf(definition->txd, options.shards) == options.shard) {
            selected.push_back(definition);
        }
    }
    std::stable_sort(selected.begin(), selected.end(),
                     [](const convert::ModelDefinition* a, const convert::ModelDefinition* b) {
                         return a->txd < b->txd;
                     });
    return selected;
}

// Shared textures this run writes: those of the shard's dictionaries, or,
// for a model list, those the listed models use.
std::vector<std::string> SharedDictionaries(
    const convert::ObjectContext& context, const ObjectOptions& options,
    const std::vector<const convert::ModelDefinition*>& selected) {
    std::set<std::string> dictionaries;
    if (options.models.empty()) {
        for (const std::string& txd : context.textures.UsedDictionaries()) {
            if (ShardOf(txd, options.shards) == options.shard) {
                dictionaries.insert(txd);
            }
        }
    } else {
        for (const convert::ModelDefinition* definition : selected) {
            for (const std::string& name : context.references.at(definition->id)) {
                const convert::ObjectTextures::Resolved* resolved =
                    context.textures.Resolve(context.catalog, definition->txd, name);
                if (resolved != nullptr && context.textures.IsShared(*resolved)) {
                    dictionaries.insert(resolved->txd);
                }
            }
        }
    }
    return std::vector<std::string>(dictionaries.begin(), dictionaries.end());
}

void PrintVerification(const verify::ObjectVerification& verification) {
    std::string colourError;
    const bool colours = convert::CheckColourRoundTrip(colourError);
    std::printf("verification: %zu differences, %zu explained, %zu loader problems; sRGB round "
                "trip of all 256 bytes: %s\n",
                verification.differences, verification.explained, verification.problems,
                colours ? "exact" : colourError.c_str());
}

void PrintContext(const convert::ObjectContext& context, ULONGLONG elapsed) {
    std::printf("catalog: %zu definitions, %zu models in scope, %zu without a DFF\n",
                context.catalog.Definitions().size(), context.models.size(),
                context.withoutDff.size());
    for (const convert::ModelDefinition* definition : context.withoutDff) {
        std::printf("  no DFF: %s %d %s\n", convert::ObjectKindName(definition->kind),
                    definition->id, definition->name.c_str());
    }
    std::printf("left to the DFF: %zu skinned clumps, %zu vehicle upgrades\n",
                context.skinned.size(), context.upgrades.size());
    for (const convert::ModelDefinition* definition : context.skinned) {
        std::printf("  skinned: %s %d %s\n", convert::ObjectKindName(definition->kind),
                    definition->id, definition->name.c_str());
    }
    std::printf("collision: %zu COL entries, %zu name no model\n", context.collisions.Entries(),
                context.collisions.Unbound());
    std::printf("IPL: %zu text and %zu stream placements, %zu LOD links out of range\n",
                context.lods.TextInstances(), context.lods.StreamInstances(),
                context.lods.BrokenLinks());
    std::printf("context ready in %llu ms\n", elapsed);
}

}

int RunConvertObjects(const std::vector<std::wstring>& args) {
    ObjectOptions options;
    std::string error;
    if (!ParseOptions(args, true, options, error)) {
        return Fail(error);
    }
    const ULONGLONG start = GetTickCount64();
    convert::ObjectContext context;
    if (!convert::OpenObjectContext(options.gameDir, options.outDir, context, error)) {
        return Fail(error);
    }
    PrintContext(context, GetTickCount64() - start);
    const std::vector<const convert::ModelDefinition*> selected = SelectModels(context, options);
    size_t sharedWritten = 0;
    for (const std::string& txd : SharedDictionaries(context, options, selected)) {
        if (!convert::WriteSharedTextures(context, txd, sharedWritten, error)) {
            return Fail(txd + ": " + error);
        }
    }
    std::printf("shared textures written: %zu\n", sharedWritten);
    verify::ObjectVerification verification;
    int failures = 0;
    size_t embedded = 0;
    size_t shared = 0;
    size_t loose = 0;
    for (const convert::ModelDefinition* definition : selected) {
        convert::ObjectConversion result;
        error.clear();
        const std::string path = convert::ObjectAssetPath(*definition);
        if (!convert::ConvertObject(context, *definition, result, error)) {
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
        if (options.verify && !verify::VerifyObject(context, *definition, {},
                                                    !options.models.empty(), verification)) {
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
    return failures == 0 ? 0 : 1;
}

int RunVerifyObjects(const std::vector<std::wstring>& args) {
    ObjectOptions options;
    std::string error;
    if (!ParseOptions(args, false, options, error)) {
        return Fail(error);
    }
    const ULONGLONG start = GetTickCount64();
    convert::ObjectContext context;
    if (!convert::OpenObjectContext(options.gameDir, options.outDir, context, error)) {
        return Fail(error);
    }
    const std::vector<const convert::ModelDefinition*> selected = SelectModels(context, options);
    verify::ObjectVerification verification;
    int failures = 0;
    for (const convert::ModelDefinition* definition : selected) {
        if (!verify::VerifyObject(context, *definition, options.glbOverride,
                                  !options.models.empty(), verification)) {
            ++failures;
        }
    }
    std::printf("%zu model(s) verified, %d with differences; %llu ms\n", selected.size(),
                failures, GetTickCount64() - start);
    PrintVerification(verification);
    return failures == 0 ? 0 : 1;
}
