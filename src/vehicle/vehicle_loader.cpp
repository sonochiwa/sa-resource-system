#include "vehicle/vehicle_loader.h"

#include "core/byte_stream.h"
#include "core/log.h"
#include "core/module.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/rw_api.h"
#include "model/clump_record.h"
#include "model/gltf_document.h"
#include "model/record_clump.h"
#include "native/native_file.h"
#include "native/native_store.h"
#include "object/object_txd.h"
#include "texture/txd_builder.h"
#include "vehicle/paintjobs.h"
#include "vehicle/vehicle_materials.h"
#include "vehicle/vehicle_record.h"
#include "vfs/content_index.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace vehicle {
namespace {

std::set<int32_t> g_loadedFromAsset;

// The model info of an asset: a vehicle whose IDE type is its data's class.
void* SupportedModelInfo(const vfs::VehicleAsset& asset, VehicleClass& vehicleClass) {
    void* modelInfo = game::ModelInfo(asset.legacyId);
    if (!modelInfo || !game::IsVehicleModel(modelInfo)) {
        return nullptr;
    }
    if (!ClassFromVehicleType(asset.vehicleType, vehicleClass) ||
        static_cast<int32_t>(vehicleClass) != game::VehicleType(modelInfo)) {
        core::Log("%s: vehicleType %s does not match the vehicles.ide type",
                  asset.modelName.c_str(), asset.vehicleType.c_str());
        return nullptr;
    }
    return modelInfo;
}

// The asset data's colours replace carcols.dat, as CVehicleModelInfo::
// LoadVehicleColours would set them from one car or car4 line: the first
// eight combinations (it reads eight from a line), pairs with tertiary and
// quaternary 0. The registry accepted only byte indices in pairs or
// quadruples.
void ApplyColours(const vfs::VehicleAsset& asset, void* modelInfo) {
    if (asset.colors.empty()) {
        return;
    }
    if (asset.colors.size() > game::kVehicleColourSlots) {
        core::Log("%s: %u colour combinations; the engine keeps the first eight",
                  asset.modelName.c_str(), static_cast<unsigned>(asset.colors.size()));
    }
    uint8_t combinations[game::kVehicleColourSlots][4] = {};
    const size_t count = std::min(asset.colors.size(), game::kVehicleColourSlots);
    for (size_t i = 0; i < count; ++i) {
        const std::vector<int>& colours = asset.colors[i];
        for (size_t slot = 0; slot < colours.size() && slot < 4; ++slot) {
            combinations[i][slot] = static_cast<uint8_t>(colours[slot]);
        }
    }
    game::SetVehicleColours(modelInfo, combinations, count);
}

// The record of a model: from its native file when the stream holds one, else
// planned from the glb (its streamed copy, or the file).
bool ReadRecord(const vfs::VehicleAsset& asset, VehicleClass vehicleClass, game::RwStream* stream,
                VehicleRecord& record, bool& fromNative, std::string& error) {
    const uint8_t* data = nullptr;
    size_t size = 0;
    if (!game::MemoryStreamBytes(stream, data, size)) {
        data = nullptr;
        size = 0;
    }
    native::FileView view;
    if (native::ReadNativeFile(data, size, view) && view.kind == native::Kind::kClump &&
        ReadVehicleRecord(view.payload, view.payloadSize, record)) {
        fromNative = true;
        return true;
    }
    record = {};
    model::GltfDocument document;
    const bool inStream = !native::IsNativeFile(data, size);
    const model::GlbView glb = inStream ? model::GlbInBuffer(data, size) : model::GlbView{};
    if (!document.Load(asset.glbPath, error, glb)) {
        return false;
    }
    if (!PlanVehicleRecord(document, vehicleClass, asset.modelName, record, error)) {
        return false;
    }
    core::Log("%s: %u frames, %u atomics", asset.modelName.c_str(),
              static_cast<unsigned>(record.clump.frames.size()),
              static_cast<unsigned>(record.clump.atomics.size()));
    return true;
}

bool FoundInVehicleTxd(const std::string& name) {
    game::RwTexDictionary* dictionary = game::VehicleTxd();
    return dictionary && game::RwTexDictionaryFindNamedTexture(dictionary, name.c_str());
}

// Names looked up in vehicle.txd are recorded in the check block of the
// native dictionary with the answer, so a changed vehicle.txd is noticed.
texture::DictionarySource SourceOf(const vfs::VehicleAsset& asset, std::vector<uint8_t>& check) {
    texture::DictionarySource source;
    source.glbDirectory = asset.directory;
    source.contentRoot = vfs::ContentRoot();
    source.providedElsewhere = [&check](const std::string& name) {
        const bool found = FoundInVehicleTxd(name);
        core::ByteWriter writer(check);
        writer.String(name);
        writer.Value(static_cast<uint8_t>(found ? 1 : 0));
        return found;
    };
    return source;
}

std::vector<uint8_t> PaintjobDictionary(const vfs::VehicleAsset& asset,
                                        const model::GltfDocument& document, size_t index,
                                        std::vector<uint8_t>& check) {
    const std::vector<const cgltf_image*> images = PaintjobImages(document);
    if (index >= images.size() || !images[index]) {
        return {};
    }
    return texture::BuildImageDictionary(document, *images[index], SourceOf(asset, check));
}

}  // namespace

bool LoadClump(game::RwStream* stream, int32_t modelId) {
    g_loadedFromAsset.erase(modelId);
    const vfs::VehicleAsset* asset = vfs::FindVehicle(modelId);
    VehicleClass vehicleClass = VehicleClass::kAutomobile;
    void* modelInfo = asset ? SupportedModelInfo(*asset, vehicleClass) : nullptr;
    if (!modelInfo) {
        return false;
    }
    VehicleRecord record;
    bool fromNative = false;
    std::string error;
    game::RpClump* clump = nullptr;
    if (ReadRecord(*asset, vehicleClass, stream, record, fromNative, error)) {
        // Texture names resolve from vehicle.txd first, then from the model's
        // own dictionary, as while RpClumpStreamRead reads a vehicle DFF.
        game::UseCommonVehicleTexDictionary();
        clump = model::CreateClumpFromRecord(record.clump, error);
        game::StopUsingCommonVehicleTexDictionary();
    }
    if (!clump) {
        core::Log("%s: %s", asset->modelName.c_str(), error.c_str());
        return false;
    }
    if (!fromNative) {
        native::SaveTarget(modelId, native::WriteNativeFile(native::Kind::kClump, {},
                                                            WriteVehicleRecord(record)));
    }
    // The DFF reader builds the collision before SetClump runs.
    game::ReadVehicleCollision(modelInfo, record.collision.data(),
                               static_cast<uint32_t>(record.collision.size()));
    ApplyColours(*asset, modelInfo);
    AssignPaintjobSlots(modelInfo, record.paintjobs, asset->modelName.c_str());
    game::SetModelClump(modelInfo, clump);
    if (modelId == game::kJourneyModelId) {
        game::SetVehicleDoorCount(modelInfo, game::kJourneyDoors);
    }
    g_loadedFromAsset.insert(modelId);
    core::Log("%s: model %d loaded from %s", asset->modelName.c_str(), modelId,
              core::Narrow(asset->glbPath).c_str());
    return true;
}

bool LoadedFromAsset(int32_t modelId) {
    return g_loadedFromAsset.count(modelId) != 0;
}

bool NativeDictionaryCurrent(const uint8_t* check, size_t size) {
    core::ByteReader reader(check, size);
    while (reader.Ok() && reader.Offset() < size) {
        std::string name;
        uint8_t found = 0;
        if (reader.String(name) && reader.Value(found) && FoundInVehicleTxd(name) != (found != 0)) {
            return false;
        }
    }
    return reader.Ok();
}

std::vector<uint8_t> BuildTxd(int32_t txdIndex, const model::GlbView& glb,
                              std::vector<uint8_t>& check) {
    for (const vfs::VehicleAsset& asset : vfs::Vehicles()) {
        VehicleClass vehicleClass = VehicleClass::kAutomobile;
        void* modelInfo = game::ModelInfo(asset.legacyId);
        if (!modelInfo || !SupportedModelInfo(asset, vehicleClass)) {
            continue;
        }
        size_t paintjob = game::kVehicleRemapCount;
        for (size_t i = 0; i < game::kVehicleRemapCount; ++i) {
            paintjob = game::RemapTxdSlot(modelInfo, i) == txdIndex ? i : paintjob;
        }
        const bool own = game::ModelTxdIndex(modelInfo) == txdIndex;
        if (!own && paintjob == game::kVehicleRemapCount) {
            continue;
        }
        model::GltfDocument document;
        std::string error;
        if (!document.Load(asset.glbPath, error, glb)) {
            core::Log("%s: %s", asset.modelName.c_str(), error.c_str());
            return {};
        }
        if (!own) {
            return PaintjobDictionary(asset, document, paintjob, check);
        }
        texture::DictionarySource source = SourceOf(asset, check);
        source.excluded = PaintjobImages(document);
        source.copies = ConventionCopies(document, source.providedElsewhere);
        // Upgrade parts name the vehicle's dictionary and look their textures
        // up in vehicle.txd first, as the vehicle does.
        const object::DictionaryMembers members =
            object::LoadDictionaryMembers(txdIndex, source.providedElsewhere);
        core::Log("%s: texture dictionary %d built from the asset and %u parts",
                  asset.modelName.c_str(), txdIndex,
                  static_cast<unsigned>(members.parts.size()));
        return texture::BuildOwnedDictionary(document, source, members.parts);
    }
    return {};
}

std::vector<uint8_t> BuildNativeModel(int32_t modelId) {
    const vfs::VehicleAsset* asset = vfs::FindVehicle(modelId);
    VehicleClass vehicleClass = VehicleClass::kAutomobile;
    if (!asset || !SupportedModelInfo(*asset, vehicleClass)) {
        return {};
    }
    model::GltfDocument document;
    VehicleRecord record;
    std::string error;
    if (!document.Load(asset->glbPath, error) ||
        !PlanVehicleRecord(document, vehicleClass, asset->modelName, record, error)) {
        return {};
    }
    return native::WriteNativeFile(native::Kind::kClump, {}, WriteVehicleRecord(record));
}

std::vector<uint8_t> BuildNativeDictionary(int32_t txdIndex) {
    std::vector<uint8_t> check;
    const std::vector<uint8_t> file = BuildTxd(txdIndex, {}, check);
    return file.empty() ? file
                        : native::WriteNativeFile(native::Kind::kTextureDictionary, check, file);
}

}  // namespace vehicle
