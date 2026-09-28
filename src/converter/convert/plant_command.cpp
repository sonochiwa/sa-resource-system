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

// The DFF stems of models\grass, sorted; the options select all or some.
std::vector<std::string> PlantModels(const AssetOptions& options) {
    std::vector<std::string> stems;
    std::error_code code;
    const std::filesystem::path directory =
        options.gameDir / std::filesystem::u8path(kGrassDirectory);
    for (const auto& entry : std::filesystem::directory_iterator(directory, code)) {
        std::string stem;
        std::string extension;
        SplitFileName(PathToUtf8(entry.path().filename()), stem, extension);
        const bool selected = !options.assetsGiven || options.allPlants ||
                              std::find(options.plants.begin(), options.plants.end(), stem) !=
                                  options.plants.end();
        if (entry.is_regular_file(code) && extension == "dff" && selected) {
            stems.push_back(stem);
        }
    }
    std::sort(stems.begin(), stems.end());
    return stems;
}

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
    TextureBinder binder(document, grass, none, kGrassTextureUri,
                         options.outDir / kTextureCacheDir);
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

int ConvertPlantAssets(const AssetOptions& options) {
    LibrwSession session;
    std::vector<uint8_t> bytes;
    TextureDictionary grass;
    std::string error;
    if (!session.Start(error) ||
        !ReadFileBytes(options.gameDir / std::filesystem::u8path(kGrassTxd), bytes, error) ||
        !LoadTextureDictionary(session, bytes, "plant1", grass, error)) {
        // The librw session redirects stderr to capture its messages.
        std::printf("error: %s\n", error.c_str());
        return 1;
    }
    const std::vector<std::string> stems = PlantModels(options);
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

}
