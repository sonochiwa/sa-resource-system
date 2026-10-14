#include "converter/convert/plant_command.h"

#include "converter/ascii_text.h"
#include "converter/convert/dff_model.h"
#include "converter/convert/material_builder.h"
#include "converter/convert/object_catalog.h"
#include "converter/convert/object_scene.h"
#include "converter/convert/texture_binder.h"
#include "converter/convert/texture_library.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_writer.h"
#include "converter/librw_session.h"
#include "converter/verify/plant_verifier.h"

#include <algorithm>
#include <cstdio>
#include <system_error>

namespace convert {

namespace {

constexpr const char* kGenerator = "ResourceConverter";
constexpr const char* kGrassDirectory = "models/grass";
// The grass textures: their folder is the plant1.txd texture set.
constexpr const char* kGrassTxd = "models/grass/plant1.txd";
constexpr const char* kGrassTextureUri = "../textures/grass/";
constexpr const char* kPlantFolder = "plants";

bool ConvertPlant(LibrwSession& session, const TextureDictionary& grass,
                  const AssetOptions& options, const std::string& stem,
                  std::vector<std::string>& notes, std::string& error) {
    std::vector<uint8_t> dff;
    SourceModel source;
    const std::filesystem::path path =
        options.gameDir / std::filesystem::u8path(kGrassDirectory) / (stem + ".dff");
    if (!ReadFileBytes(path, dff, error) || !LoadSourceModel(session, dff, source, error)) {
        return false;
    }
    gltf::Document document;
    document.generator = kGenerator;
    const TextureDictionary none;
    TextureBinder binder(document, grass, none, kGrassTextureUri);
    MaterialBuilder materials(document, binder, notes);
    materials.DisableVehicleConventions();
    materials.SetUvAnimations(&source.uvAnimationDictionary);
    ModelDefinition definition;
    definition.name = stem;
    definition.lower = stem;
    definition.kind = ObjectKind::Object;
    if (!BuildAtomicObjectScene(source, definition, nullptr, materials, binder, document, notes,
                                error)) {
        return false;
    }
    const std::filesystem::path directory = options.outDir /
                                            std::filesystem::u8path(kBaseContentDir) /
                                            std::filesystem::u8path(kPlantFolder);
    return MakeDirectories(directory, error) &&
           gltf::WriteGlb(document, directory / (stem + ".glb"), error);
}

}

bool SelectPlantModels(const AssetOptions& options, std::vector<std::string>& stems,
                       std::string& error) {
    stems.clear();
    std::error_code code;
    const auto directory = options.gameDir / std::filesystem::u8path(kGrassDirectory);
    std::filesystem::directory_iterator current(directory, code), end;
    while (!code && current != end) {
        std::string stem;
        std::string extension;
        SplitFileName(PathToUtf8(current->path().filename()), stem, extension);
        const bool selected = !options.assetsGiven || options.allPlants ||
                              std::find(options.plants.begin(), options.plants.end(), stem) !=
                                  options.plants.end();
        const bool regular = current->is_regular_file(code);
        if (code) {
            break;
        }
        if (regular && extension == "dff" && selected) {
            stems.push_back(stem);
        }
        current.increment(code);
    }
    if (code) {
        error = "cannot enumerate grass models: " + code.message();
        return false;
    }
    std::sort(stems.begin(), stems.end());
    for (const std::string& requested : options.plants) {
        if (std::find(stems.begin(), stems.end(), requested) == stems.end()) {
            error = "plant model " + requested + " has no models/grass DFF";
            return false;
        }
    }
    if (stems.empty()) {
        error = "no plant models selected in models/grass";
        return false;
    }
    return true;
}

namespace {

int ConvertPlantFiles(const AssetOptions& options) {
    LibrwSession session;
    std::vector<uint8_t> bytes;
    TextureDictionary grass;
    std::string error;
    std::vector<std::string> stems;
    if (!SelectPlantModels(options, stems, error) || !session.Start(error) ||
        !ReadFileBytes(options.gameDir / std::filesystem::u8path(kGrassTxd), bytes, error) ||
        !LoadTextureDictionary(session, bytes, "plant1", grass, error)) {
        // The librw session redirects stderr to capture its messages.
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    int failures = 0;
    for (const std::string& stem : stems) {
        std::vector<std::string> notes;
        error.clear();
        if (!ConvertPlant(session, grass, options, stem, notes, error)) {
            std::printf("%s/%s.glb: FAILED: %s\n", kPlantFolder, stem.c_str(), error.c_str());
            ++failures;
            continue;
        }
        std::printf("%s/%s.glb\n", kPlantFolder, stem.c_str());
        for (const std::string& note : notes) {
            std::printf("  note: %s\n", note.c_str());
        }
    }
    std::printf("%zu plant model(s), %d failed\n", stems.size(), failures);
    return failures;
}

}  // namespace

int ConvertPlantAssets(const AssetOptions& options) {
    const int failures = ConvertPlantFiles(options);
    // Conversion must release its librw session before verification opens one.
    return failures == 0 && options.verify ? verify::VerifyPlantAssets(options) : failures;
}

}  // namespace convert
