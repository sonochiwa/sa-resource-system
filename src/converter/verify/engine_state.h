#pragma once

#include "converter/convert/dff_model.h"
#include "converter/formats/skin_plugins.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// What RenderWare is handed for a model before the game's model info sees
// it: the clump RpClumpStreamRead builds from the vanilla DFF, and the clump
// the loader builds from the glb, planned by the loader's own code. The two
// are compared value by value (engine_compare.h).
namespace verify {

struct EngineFrame {
    std::string name;
    int parent = -1;
    // HAnim bone ID, or -1 for a frame without HAnim data.
    int boneId = -1;
    // Right, up, at and position, as the RwFrame matrix holds them.
    std::array<float, 12> matrix{};
    // Loader frames the engine destroys (members of collapsed vehicle parts)
    // or takes out of the hierarchy (vehicle extras) before any other reads.
    bool destroyed = false;
    bool detached = false;
};

struct EngineMesh {
    // Position in the geometry's material list.
    uint32_t material = 0;
    std::vector<uint32_t> indices;
};

struct EngineGeometry {
    bool normals = false;
    std::vector<std::array<float, 3>> positions;
    std::vector<std::array<float, 3>> normalVectors;
    std::vector<std::vector<std::array<float, 2>>> texCoords;
    std::vector<std::array<uint8_t, 4>> prelight;
    std::vector<std::array<uint8_t, 4>> night;
    // The mesh header: triangle strips or lists, meshes in draw order.
    bool strips = false;
    std::vector<EngineMesh> meshes;
    // The texture name of each material in list order, lower case.
    std::vector<std::string> materials;
    bool skinned = false;
    formats::Skin skin;
};

struct EngineAtomic {
    // Index into EngineClump::frames.
    int frame = -1;
    EngineGeometry geometry;
};

// The loader's layout for a model: the model kinds of format.md 3.
enum class LoaderLayout {
    kVehicle,
    kAtomicObject,
    kClumpObject,
    kAnimatedObject,
    kWeapon,
    kPed,
    kNamedClump,
};

struct EngineClump {
    std::vector<EngineFrame> frames;
    // In the order the atomics are added to the clump.
    std::vector<EngineAtomic> atomics;
};

EngineClump DffEngineClump(const convert::SourceModel& model);

// vehicleType is asset.json's (vehicles only).
bool LoaderEngineClump(const std::filesystem::path& glbPath, LoaderLayout layout,
                       const std::string& modelName, const std::string& vehicleType,
                       EngineClump& clump, std::string& error);

}
