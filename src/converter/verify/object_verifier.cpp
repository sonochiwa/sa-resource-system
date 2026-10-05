#include "converter/verify/object_verifier.h"

#include "converter/ascii_text.h"
#include "converter/convert/asset_glb.h"
#include "converter/convert/colour_space.h"
#include "converter/convert/object_data.h"
#include "converter/convert/object_scene.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_reader.h"
#include "converter/json_reader.h"
#include "converter/verify/asset_data.h"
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

std::set<std::string> NameSet(const JsonValue* array) {
    std::set<std::string> names;
    for (size_t i = 0; array != nullptr && i < array->items.size(); ++i) {
        names.insert(array->items[i].text);
    }
    return names;
}

// A path the data names must be the asset of that model and a model the
// conversion covers.
void CheckPath(const convert::ObjectContext& context, const char* key, const std::string& path,
               const convert::ModelDefinition* target, CompareReport& report) {
    if (target != nullptr && !convert::IsConverted(context, target)) {
        report.explained.push_back(std::string(key) + " model " + target->name +
                                   " is not converted; the data does not name it");
        target = nullptr;
    }
    const std::string expected = target != nullptr ? convert::ObjectAssetPath(*target) : "";
    if (path != expected) {
        report.differences.push_back(std::string("asset data ") + key + " '" + path +
                                     "', expected '" + expected + "'");
    }
}

void CheckData(const convert::ObjectContext& context, const convert::ModelDefinition& definition,
               const std::filesystem::path& glbPath, const JsonValue& data,
               CompareReport& report) {
    const auto differ = [&](const std::string& what) {
        report.differences.push_back("asset data " + what);
    };
    const std::string type = RegistryType(convert::ObjectAssetPath(definition), glbPath);
    if (type != convert::ObjectAssetType(definition)) {
        differ("reads as type " + type + ", not " + convert::ObjectAssetType(definition));
    }
    if (convert::IsUpgradePart(definition) &&
        data.StringOr("slot", "") != convert::UpgradeSlotOf(definition.lower)) {
        differ("slot differs from the one the engine derives from the name");
    }
    if (data.NumberOr("legacyId", -1) != definition.id) {
        differ("legacyId differs from the IDE ID " + std::to_string(definition.id));
    }
    const bool clump = definition.kind == convert::ObjectKind::Clump;
    if (!clump && static_cast<float>(data.NumberOr("drawDistance", -1)) !=
                      definition.drawDistance) {
        differ("drawDistance differs from the IDE value");
    }
    const bool atomic = definition.kind == convert::ObjectKind::Object ||
                        definition.kind == convert::ObjectKind::TimedObject;
    uint32_t unnamed = 0;
    const std::vector<std::string> expected =
        convert::ObjectFlagNames(definition, definition.flags, unnamed);
    const std::set<std::string> expectedSet(expected.begin(), expected.end());
    if (NameSet(data.Find("flags")) != expectedSet) {
        differ("flags differ from the IDE flags");
    }
    if (static_cast<uint32_t>(data.NumberOr("legacyFlags", 0)) != unnamed) {
        differ("legacyFlags differ from the IDE flag bits without a name " +
               FormatHex(unnamed, 8));
    }
    if (definition.kind == convert::ObjectKind::TimedObject &&
        (data.NumberOr("timeOn", -1) != definition.timeOn ||
         data.NumberOr("timeOff", -1) != definition.timeOff)) {
        differ("timeOn or timeOff differ from the IDE hours");
    }
    const convert::ModelDefinition* partner =
        definition.otherTimeModel >= 0 ? context.catalog.ById(definition.otherTimeModel) : nullptr;
    CheckPath(context, "timePair", data.StringOr("timePair", ""), partner, report);
    if (definition.kind == convert::ObjectKind::AnimatedObject ||
        definition.kind == convert::ObjectKind::Weapon) {
        const JsonValue* block = data.Find("animationBlock");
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
    CheckPath(context, "lodModel", data.StringOr("lodModel", ""), lod, report);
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
    const std::string path = convert::ObjectAssetPath(definition);
    const std::filesystem::path glbPath =
        glbOverride.empty() ? convert::AssetGlbPath(context.outDir, path) : glbOverride;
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
    JsonValue data;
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
        ReadAssetData(glbPath, data, error) &&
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
        CheckData(context, definition, glbPath, data, report);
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
    CheckData(context, definition, glbPath, data, report);
    Print(report, problems, detailed);
    result.differences += report.differences.size();
    result.explained += report.explained.size();
    result.problems += problems.size();
    return report.differences.empty() && problems.empty();
}

}
