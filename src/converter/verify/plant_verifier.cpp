#include "converter/verify/plant_verifier.h"

#include "converter/convert/asset_glb.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/object_catalog.h"
#include "converter/convert/plant_command.h"
#include "converter/convert/texture_library.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_reader.h"
#include "converter/librw_session.h"
#include "converter/verify/engine_compare.h"
#include "converter/verify/object_glb.h"
#include "converter/verify/object_reference.h"
#include "converter/verify/state_compare.h"

#include <cstdio>

namespace verify {
namespace {

bool VerifyPlant(LibrwSession& session, const convert::TextureDictionary& grass,
                 const convert::AssetOptions& options, const std::string& stem) {
    const auto path = options.glbOverride.empty()
                          ? convert::AssetGlbPath(options.outDir, "plants/" + stem)
                          : options.glbOverride;
    std::printf("verify plants/%s: %s\n", stem.c_str(), PathToUtf8(path).c_str());
    convert::ModelDefinition definition;
    definition.name = stem;
    definition.lower = stem;
    definition.kind = convert::ObjectKind::Object;
    convert::SourceModel source;
    gltf::LoadedGlb glb;
    ObjectState reference;
    ObjectState converted;
    std::vector<uint8_t> bytes;
    std::vector<std::string> problems;
    std::string error;
    if (!ReadFileBytes(options.gameDir / "models" / "grass" / (stem + ".dff"), bytes, error) ||
        !convert::LoadSourceModel(session, bytes, source, error) || !glb.Load(path, error) ||
        !BuildObjectGlbState(glb, path, definition, converted, problems, error)) {
        std::printf("  FAILED: %s\n", error.c_str());
        return false;
    }
    CompareReport report;
    const convert::TextureDictionary none;
    BuildObjectReference(source, definition, nullptr, grass, none, reference, report.explained);
    CompareStates(reference.model, converted.model, report);
    CompareEngine(source, path, LoaderLayout::kAtomicObject, stem, "", report);
    CompareLines("2dfx", reference.effects, converted.effects, true, report);
    CompareLines("breakable", reference.breakables, converted.breakables, false, report);
    CompareLines("UV animation", reference.uvAnimations, converted.uvAnimations, false, report);
    CompareLines("tag layer", reference.tagLayers, converted.tagLayers, false, report);
    for (const std::string& line : report.summary) {
        std::printf("  %s\n", line.c_str());
    }
    for (const std::string& line : report.explained) {
        std::printf("  explained: %s\n", line.c_str());
    }
    for (const std::string& line : report.differences) {
        std::printf("  DIFFERENCE: %s\n", line.c_str());
    }
    for (const std::string& line : problems) {
        std::printf("  loader problem: %s\n", line.c_str());
    }
    std::printf("  differences: %zu, explained: %zu, loader problems: %zu\n",
                report.differences.size(), report.explained.size(), problems.size());
    return report.differences.empty() && problems.empty();
}

}  // namespace

int VerifyPlantAssets(const convert::AssetOptions& options) {
    LibrwSession session;
    convert::TextureDictionary grass;
    std::vector<uint8_t> bytes;
    std::vector<std::string> stems;
    std::string error;
    if (!convert::SelectPlantModels(options, stems, error) || !session.Start(error) ||
        !ReadFileBytes(options.gameDir / "models" / "grass" / "plant1.txd", bytes, error) ||
        !convert::LoadTextureDictionary(session, bytes, "plant1", grass, error)) {
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const std::string& stem : stems) {
        failures += VerifyPlant(session, grass, options, stem) ? 0 : 1;
    }
    std::printf("%zu plant model(s) verified, %d with differences\n", stems.size(), failures);
    return failures;
}

}  // namespace verify
