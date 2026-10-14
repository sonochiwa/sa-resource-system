#include "converter/verify/vehicle_verifier.h"

#include "converter/ascii_text.h"
#include "converter/convert/asset_glb.h"
#include "converter/convert/colour_space.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/frame_plan.h"
#include "converter/convert/handling_definition.h"
#include "converter/convert/vehicle_command.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/convert/vehicle_data.h"
#include "converter/convert/vehicle_definition.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_reader.h"
#include "converter/json_reader.h"
#include "converter/verify/asset_data.h"
#include "converter/verify/dff_state.h"
#include "converter/verify/engine_compare.h"
#include "converter/verify/glb_state.h"
#include "converter/verify/reference_state.h"
#include "converter/verify/state_compare.h"

#include <cstdio>

namespace verify {

namespace {

// CVehicleModelInfo::m_anRemapTxds holds four paintjobs (AddRemap, 0x4C86D0).
constexpr size_t kMaxPaintjobs = 4;

// The class the loader reads: the vehicleType of the root node's data.
bool ReadDataClass(const std::filesystem::path& glb, vehicle::VehicleClass vehicleClass,
                   std::string& type, std::string& error) {
    JsonValue data;
    if (!ReadAssetData(glb, data, error)) {
        error = PathToUtf8(glb) + ": " + error;
        return false;
    }
    type = data.StringOr("vehicleType", "");
    vehicle::VehicleClass actual;
    if (!vehicle::ClassFromVehicleType(type, actual)) {
        error = PathToUtf8(glb) + ": unknown vehicleType '" + type + "'";
        return false;
    }
    if (actual != vehicleClass) {
        error = PathToUtf8(glb) + ": vehicleType differs from the original IDE";
        return false;
    }
    return true;
}

bool CompareData(const convert::GameFiles& files,
                 const convert::VehicleDefinition& definition,
                 vehicle::VehicleClass vehicleClass, const std::filesystem::path& glb,
                 CompareReport& report, std::string& error) {
    convert::HandlingDefinition handling;
    JsonValue data;
    std::string expected;
    std::vector<std::string> notes;
    if (!convert::LoadHandlingDefinition(files, definition.handlingId, handling, error) ||
        !ReadAssetData(glb, data, error) ||
        !convert::BuildVehicleData(definition, handling, vehicleClass, {}, expected, notes,
                                   error)) {
        return false;
    }
    // Texture metadata depends on which images the scene embeds; texture
    // states are compared separately from the IDE and handling data.
    for (size_t i = 0; i < data.memberNames.size(); ++i) {
        if (data.memberNames[i] == "textures") {
            data.memberNames.erase(data.memberNames.begin() + i);
            data.memberValues.erase(data.memberValues.begin() + i);
            break;
        }
    }
    std::string difference;
    if (!SameAssetData(data, expected, difference)) {
        report.differences.push_back("vehicle data: " + difference);
    } else {
        report.summary.push_back("vehicle IDE, colours, upgrades and handling data match");
    }
    return true;
}

bool BuildReference(convert::GameFiles& files, LibrwSession& session,
                    const convert::TextureDictionary& shared,
                    const convert::VehicleDefinition& definition,
                    vehicle::VehicleClass vehicleClass, convert::SourceModel& model,
                    ModelState& state, std::vector<std::string>& explanations,
                    std::string& error) {
    const std::string name = ToLowerAscii(definition.model);
    std::vector<uint8_t> dff;
    std::vector<uint8_t> txd;
    convert::TextureDictionary modelTextures;
    if (!files.ReadImgEntry(name + ".dff", dff, error) ||
        !convert::LoadSourceModel(session, dff, model, error) ||
        !files.ReadImgEntry(ToLowerAscii(definition.txd) + ".txd", txd, error) ||
        !convert::LoadTextureDictionary(session, txd, definition.txd, modelTextures, error)) {
        return false;
    }
    std::vector<convert::FramePlan> plans;
    std::vector<std::string> notes;
    if (!convert::PlanFrames(model, vehicleClass, name, plans, notes, error)) {
        return false;
    }
    BuildReferenceState(model, plans, vehicleClass, name, shared, modelTextures, state,
                        explanations);
    for (const std::string& txdName : files.PaintjobTxds(name)) {
        std::vector<uint8_t> bytes;
        convert::TextureDictionary paintjob;
        if (!files.ReadImgEntry(txdName + ".txd", bytes, error) ||
            !convert::LoadTextureDictionary(session, bytes, txdName, paintjob, error)) {
            return false;
        }
        // CVehicle::SetRemap applies GetFirstTexture (0x734940): the last
        // texture of the file.
        if (!paintjob.textures.empty() && state.paintjobs.size() < kMaxPaintjobs) {
            const convert::TextureImage& image = paintjob.textures.back();
            state.paintjobs.push_back(DescribeTexture(image));
        }
    }
    return true;
}

void Print(const CompareReport& report, const std::vector<std::string>& problems) {
    for (const std::string& line : report.summary) {
        std::printf("  %s\n", line.c_str());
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

bool VerifyVehicle(convert::GameFiles& files, LibrwSession& session,
                   const convert::TextureDictionary& shared, const std::string& model,
                   const std::filesystem::path& outDir, const std::filesystem::path& glbOverride) {
    const std::filesystem::path glbPath =
        glbOverride.empty()
            ? convert::AssetGlbPath(outDir, std::string(convert::kVehiclesDir) + "/" + model)
            : glbOverride;
    std::printf("verify vehicles/%s: %s\n", model.c_str(), PathToUtf8(glbPath).c_str());
    convert::VehicleDefinition definition;
    vehicle::VehicleClass vehicleClass = vehicle::VehicleClass::kAutomobile;
    std::string vehicleType;
    convert::SourceModel source;
    ModelState reference;
    ModelState converted;
    CompareReport report;
    gltf::LoadedGlb glb;
    std::vector<std::string> problems;
    std::string error;
    const bool loaded =
        convert::LoadVehicleDefinition(files, model, definition, error) &&
        vehicle::ClassFromIdeType(definition.ideType, vehicleClass) &&
        ReadDataClass(glbPath, vehicleClass, vehicleType, error) &&
        BuildReference(files, session, shared, definition, vehicleClass, source, reference,
                       report.explained, error) &&
        glb.Load(glbPath, error) &&
        BuildGlbState(glb, glbPath, vehicleClass, model, converted, problems, error) &&
        CompareData(files, definition, vehicleClass, glbPath, report, error);
    if (!loaded) {
        std::printf("  FAILED: %s\n", error.c_str());
        return false;
    }
    CompareStates(reference, converted, report);
    // In order: an entry's index goes into its corona ID and flicker seed
    // (CEntity::ProcessLightsForEntity, 0x6FC7A0).
    CompareLines("2dfx", reference.effects, converted.effects, true, report);
    CompareEngine(source, glbPath, LoaderLayout::kVehicle, model, vehicleType, report);
    std::string colourError;
    if (!convert::CheckColourRoundTrip(colourError)) {
        report.differences.push_back("colour space: " + colourError);
    }
    Print(report, problems);
    return report.differences.empty() && problems.empty();
}

int VerifyVehicleAssets(const convert::AssetOptions& options) {
    convert::GameFiles files;
    LibrwSession session;
    convert::TextureDictionary shared;
    std::vector<std::string> models;
    std::string error;
    if (!files.Open(options.gameDir, error) ||
        !convert::SelectVehicles(files, options, models, error) || !session.Start(error) ||
        !convert::LoadSharedVehicleTextures(files, session, shared, error)) {
        // The librw session redirects stderr to capture its messages.
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const std::string& vehicle : models) {
        if (!VerifyVehicle(files, session, shared, vehicle, options.outDir, options.glbOverride)) {
            ++failures;
        }
    }
    std::printf("%zu vehicle(s) verified, %d with differences\n", models.size(), failures);
    return failures;
}

}
