#include "converter/verify/object_verifier.h"

#include "converter/ascii_text.h"
#include "converter/convert/colour_space.h"
#include "converter/convert/object_manifest.h"
#include "converter/convert/object_scene.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_reader.h"
#include "converter/json_reader.h"
#include "converter/verify/cutscene_verifier.h"
#include "converter/verify/engine_compare.h"
#include "converter/verify/object_glb.h"
#include "converter/verify/object_reference.h"
#include "converter/verify/state_compare.h"

#include <algorithm>
#include <cstdio>
#include <set>

namespace verify {

namespace {

constexpr size_t kShownMismatches = 4;

void CompareLines(const char* what, std::vector<std::string> reference,
                  std::vector<std::string> converted, bool ordered, CompareReport& report) {
    if (!ordered) {
        std::sort(reference.begin(), reference.end());
        std::sort(converted.begin(), converted.end());
    }
    size_t shown = 0;
    for (size_t i = 0; i < std::max(reference.size(), converted.size()); ++i) {
        const std::string left = i < reference.size() ? reference[i] : "(none)";
        const std::string right = i < converted.size() ? converted[i] : "(none)";
        if (left != right && shown++ < kShownMismatches) {
            report.differences.push_back(std::string(what) + " " + std::to_string(i) +
                                         ": DFF [" + left + "], glb [" + right + "]");
        }
    }
    if (shown > kShownMismatches) {
        report.differences.push_back(std::string(what) + ": " +
                                     std::to_string(shown - kShownMismatches) +
                                     " more mismatches");
    }
    report.summary.push_back(std::string(what) + ": " + std::to_string(reference.size()) +
                             " -> " + std::to_string(converted.size()));
}

std::set<std::string> NameSet(const JsonValue* array) {
    std::set<std::string> names;
    for (size_t i = 0; array != nullptr && i < array->items.size(); ++i) {
        names.insert(array->items[i].text);
    }
    return names;
}

// A path the manifest names must be the asset of that model and a model the
// conversion covers.
void CheckPath(const convert::ObjectContext& context, const char* key, const std::string& path,
               const convert::ModelDefinition* target, CompareReport& report) {
    if (target != nullptr && !convert::IsConverted(context, target)) {
        report.explained.push_back(std::string(key) + " model " + target->name +
                                   " is not converted; the manifest does not name it");
        target = nullptr;
    }
    const std::string expected = target != nullptr ? convert::ObjectAssetPath(*target) : "";
    if (path != expected) {
        report.differences.push_back(std::string("asset.json ") + key + " '" + path +
                                     "', expected '" + expected + "'");
    }
}

void CheckManifest(const convert::ObjectContext& context,
                   const convert::ModelDefinition& definition, const JsonValue& manifest,
                   CompareReport& report) {
    const auto differ = [&](const std::string& what) {
        report.differences.push_back("asset.json " + what);
    };
    if (manifest.StringOr("type", "") != convert::ObjectManifestType(definition)) {
        differ("type " + manifest.StringOr("type", ""));
    }
    if (convert::IsUpgradePart(definition) &&
        manifest.StringOr("slot", "") != convert::UpgradeSlotOf(definition.lower)) {
        differ("slot differs from the one the engine derives from the name");
    }
    if (manifest.NumberOr("legacyId", -1) != definition.id) {
        differ("legacyId differs from the IDE ID " + std::to_string(definition.id));
    }
    const bool clump = definition.kind == convert::ObjectKind::Clump;
    if (!clump && static_cast<float>(manifest.NumberOr("drawDistance", -1)) !=
                      definition.drawDistance) {
        differ("drawDistance differs from the IDE value");
    }
    const bool atomic = definition.kind == convert::ObjectKind::Object ||
                        definition.kind == convert::ObjectKind::TimedObject;
    uint32_t unnamed = 0;
    const std::vector<std::string> expected =
        convert::ObjectFlagNames(definition, definition.flags, unnamed);
    const std::set<std::string> expectedSet(expected.begin(), expected.end());
    if (NameSet(manifest.Find("flags")) != expectedSet) {
        differ("flags differ from the IDE flags");
    }
    if (static_cast<uint32_t>(manifest.NumberOr("legacyFlags", 0)) != unnamed) {
        differ("legacyFlags differ from the IDE flag bits without a name " +
               FormatHex(unnamed, 8));
    }
    if (definition.kind == convert::ObjectKind::TimedObject &&
        (manifest.NumberOr("timeOn", -1) != definition.timeOn ||
         manifest.NumberOr("timeOff", -1) != definition.timeOff)) {
        differ("timeOn or timeOff differ from the IDE hours");
    }
    const convert::ModelDefinition* partner =
        definition.otherTimeModel >= 0 ? context.catalog.ById(definition.otherTimeModel) : nullptr;
    CheckPath(context, "timePair", manifest.StringOr("timePair", ""),
              partner, report);
    if (definition.kind == convert::ObjectKind::AnimatedObject ||
        definition.kind == convert::ObjectKind::Weapon) {
        const JsonValue* block = manifest.Find("animationBlock");
        const bool none = ToLowerAscii(definition.animFile) == "null";
        if (block == nullptr || (none ? block->type != JsonValue::Type::Null
                                      : block->text != definition.animFile)) {
            differ("animationBlock differs from the IDE animation file " + definition.animFile);
        }
    }
    const int32_t lodId = atomic || definition.kind == convert::ObjectKind::AnimatedObject
                              ? context.lods.UniqueLod(definition.id)
                              : -1;
    const convert::ModelDefinition* lod = lodId >= 0 ? context.catalog.ById(lodId) : nullptr;
    CheckPath(context, "lod", manifest.StringOr("lod", ""),
              lod, report);
}

// The loader's layout for the IDE section of the model (format.md 9).
LoaderLayout EngineLayout(convert::ObjectKind kind) {
    switch (kind) {
    case convert::ObjectKind::AnimatedObject:
        return LoaderLayout::kAnimatedObject;
    case convert::ObjectKind::Clump:
        return LoaderLayout::kClumpObject;
    case convert::ObjectKind::Weapon:
        return LoaderLayout::kWeapon;
    default:
        return LoaderLayout::kAtomicObject;
    }
}

bool LoadManifest(const std::filesystem::path& path, JsonValue& manifest, std::string& error) {
    std::vector<uint8_t> bytes;
    return ReadFileBytes(path, bytes, error) &&
           ParseJson(std::string(bytes.begin(), bytes.end()), manifest, error);
}

void Print(const CompareReport& report, const std::vector<std::string>& problems, bool detailed) {
    if (detailed) {
        for (const std::string& line : report.summary) {
            std::printf("  %s\n", line.c_str());
        }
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

bool VerifyObject(convert::ObjectContext& context, const convert::ModelDefinition& definition,
                  const std::filesystem::path& glbOverride, bool detailed,
                  ObjectVerification& result) {
    const std::filesystem::path directory =
        convert::ObjectAssetDirectory(context.outDir, definition);
    const std::string glbName = convert::AssetSegment(definition.name) + ".glb";
    const std::filesystem::path glbPath =
        glbOverride.empty() ? directory / std::filesystem::u8path(glbName) : glbOverride;
    std::printf("verify %s: %s\n", convert::ObjectAssetPath(definition).c_str(),
                PathToUtf8(glbPath).c_str());
    std::vector<uint8_t> dff;
    convert::SourceModel model;
    convert::TextureDictionary textures;
    convert::TextureDictionary vehicleTextures;
    ObjectState reference;
    ObjectState converted;
    CompareReport report;
    gltf::LoadedGlb glb;
    JsonValue manifest;
    std::vector<std::string> problems;
    std::vector<std::string> notes;
    std::string error;
    // A skinned clump is written as a clump loaded by name is, and compared so.
    const bool skinned = std::find(context.skinned.begin(), context.skinned.end(),
                                   &definition) != context.skinned.end();
    const bool loaded =
        context.archives.Read(definition.lower + ".dff", dff, error) &&
        convert::LoadSourceModel(context.session, dff, model, error) &&
        convert::ReferencedTextures(context, definition, textures, vehicleTextures, error) &&
        LoadManifest(directory / "asset.json", manifest, error) &&
        (skinned ? CompareClumpGlb(model, definition.name, textures, vehicleTextures, glbPath,
                                   report, problems, error)
                 : glb.Load(glbPath, error) &&
                       BuildObjectGlbState(glb, glbPath, definition, converted, problems,
                                           error));
    if (!loaded) {
        std::printf("  FAILED: %s\n", error.c_str());
        ++result.differences;
        return false;
    }
    if (skinned) {
        CheckManifest(context, definition, manifest, report);
        Print(report, problems, detailed);
        result.differences += report.differences.size();
        result.explained += report.explained.size();
        result.problems += problems.size();
        return report.differences.empty() && problems.empty();
    }
    const formats::ColModel* collision =
        convert::ObjectCollision(context, definition, model, notes);
    BuildObjectReference(model, definition, collision, textures, vehicleTextures, reference,
                         report.explained);
    CompareStates(reference.model, converted.model, report);
    CompareEngine(model, glbPath, EngineLayout(definition.kind), definition.name, "", report);
    CompareLines("2dfx", reference.effects, converted.effects, true, report);
    CompareLines("breakable", reference.breakables, converted.breakables, false, report);
    CompareLines("UV animation", reference.uvAnimations, converted.uvAnimations, false, report);
    CompareLines("tag layer", reference.tagLayers, converted.tagLayers, false, report);
    CheckManifest(context, definition, manifest, report);
    Print(report, problems, detailed);
    result.differences += report.differences.size();
    result.explained += report.explained.size();
    result.problems += problems.size();
    return report.differences.empty() && problems.empty();
}

}
