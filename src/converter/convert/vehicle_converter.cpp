#include "converter/convert/vehicle_converter.h"

#include "converter/ascii_text.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/handling_definition.h"
#include "converter/convert/material_builder.h"
#include "converter/convert/texture_binder.h"
#include "converter/convert/vehicle_definition.h"
#include "converter/convert/vehicle_manifest.h"
#include "converter/convert/vehicle_scene.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_writer.h"

#include <system_error>

namespace convert {

namespace {

constexpr const char* kSharedVehicleTxd = "models/generic/vehicle.txd";
constexpr const char* kGenerator = "ResourceConverter";
// The engine binds up to four paintjob TXDs named <model>1.txd ... <model>4.txd.
constexpr int kMaxPaintjobs = 4;

bool MakeDirectories(const std::filesystem::path& directory, std::string& error) {
    std::error_code code;
    std::filesystem::create_directories(directory, code);
    if (code) {
        error = "cannot create " + PathToUtf8(directory) + ": " + code.message();
        return false;
    }
    return true;
}

bool LoadModelTextures(GameFiles& files, LibrwSession& session, const std::string& txd,
                       TextureDictionary& dictionary, std::string& error) {
    std::vector<uint8_t> bytes;
    if (!files.ReadImgEntry(txd + ".txd", bytes, error)) {
        return false;
    }
    return LoadTextureDictionary(session, bytes, txd, dictionary, error);
}

void NotePaintjobs(GameFiles& files, const std::string& model, std::vector<std::string>& notes) {
    for (int i = 1; i <= kMaxPaintjobs; ++i) {
        const std::string name = model + std::to_string(i) + ".txd";
        if (files.HasImgEntry(name)) {
            notes.push_back("paintjob " + name + " is not converted");
        }
    }
}

void NoteSource(const SourceModel& source, std::vector<std::string>& notes) {
    notes.insert(notes.end(), source.unsupported.begin(), source.unsupported.end());
    if (source.hasUvAnimations) {
        notes.push_back("UV animation dictionary is not converted");
    }
    if (source.lights > 0) {
        notes.push_back(std::to_string(source.lights) +
                        " clump lights dropped; the game never reads them");
    }
}

}

bool LoadSharedVehicleTextures(GameFiles& files, LibrwSession& session,
                               TextureDictionary& shared, std::string& error) {
    std::vector<uint8_t> bytes;
    return files.ReadLooseFile(kSharedVehicleTxd, bytes, error) &&
           LoadTextureDictionary(session, bytes, "vehicle", shared, error);
}

bool WriteSharedVehicleTextures(const TextureDictionary& shared,
                                const std::filesystem::path& outDir, std::string& error) {
    const std::filesystem::path directory = outDir / std::filesystem::u8path(kBaseContentDir) /
                                            std::filesystem::u8path(kSharedVehicleTexturesDir);
    if (!MakeDirectories(directory, error)) {
        return false;
    }
    for (const TextureImage& texture : shared.textures) {
        std::vector<uint8_t> png;
        if (!EncodePng(texture, png, error) ||
            !WriteFileBytes(directory / std::filesystem::u8path(texture.name + ".png"),
                            png.data(), png.size(), error)) {
            return false;
        }
    }
    return true;
}

bool ConvertVehicle(GameFiles& files, LibrwSession& session, const TextureDictionary& shared,
                    const std::string& model, const std::filesystem::path& outDir,
                    VehicleConversion& result, std::string& error) {
    VehicleDefinition definition;
    HandlingDefinition handling;
    VehicleClass vehicleClass = VehicleClass::Automobile;
    if (!LoadVehicleDefinition(files, model, definition, error) ||
        !LoadHandlingDefinition(files, definition.handlingId, handling, error)) {
        return false;
    }
    if (!VehicleClassFromIdeType(definition.ideType, vehicleClass)) {
        error = "unknown vehicle type " + definition.ideType;
        return false;
    }
    const std::string name = ToLowerAscii(definition.model);
    std::vector<uint8_t> dff;
    SourceModel source;
    TextureDictionary modelTextures;
    if (!files.ReadImgEntry(name + ".dff", dff, error) ||
        !LoadSourceModel(session, dff, source, error) ||
        !LoadModelTextures(files, session, ToLowerAscii(definition.txd), modelTextures, error)) {
        return false;
    }
    NoteSource(source, result.notes);
    NotePaintjobs(files, name, result.notes);
    gltf::Document document;
    document.generator = kGenerator;
    TextureBinder binder(document, shared, modelTextures, kSharedVehicleTextureUri);
    MaterialBuilder materials(document, binder, result.notes);
    if (!BuildVehicleScene(source, vehicleClass, name, materials, document, result.notes, error)) {
        return false;
    }
    if (materials.DroppedReflections() > 0) {
        result.notes.push_back(std::to_string(materials.DroppedReflections()) +
                               " reflection material plugins without an environment map dropped");
    }
    std::string manifest;
    if (!BuildVehicleManifest(definition, handling, vehicleClass, manifest, result.notes, error)) {
        return false;
    }
    const std::filesystem::path directory = outDir / std::filesystem::u8path(kBaseContentDir) /
                                            std::filesystem::u8path(kVehiclesDir) /
                                            std::filesystem::u8path(name);
    result.glb = directory / std::filesystem::u8path(name + ".glb");
    result.manifest = directory / "asset.json";
    return MakeDirectories(directory, error) && gltf::WriteGlb(document, result.glb, error) &&
           WriteFileText(result.manifest, manifest, error);
}

}
