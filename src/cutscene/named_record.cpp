#include "cutscene/named_record.h"

#include "cook/cooked_file.h"
#include "core/byte_stream.h"
#include "core/log.h"
#include "cutscene/clump_loader.h"
#include "game/rw_api.h"
#include "model/gltf_document.h"
#include "model/record_clump.h"
#include "ped/ped_loader.h"

namespace cutscene {
namespace {

// The check block of a cooked record: 1 for the ped layout, 0 for a clump.
std::vector<uint8_t> CheckOf(bool asPed) {
    return {static_cast<uint8_t>(asPed ? 1 : 0)};
}

bool ReadCookedRecord(const uint8_t* data, size_t size, bool asPed,
                      model::ClumpRecord& record) {
    cook::CookedView view;
    const std::vector<uint8_t> check = CheckOf(asPed);
    if (!cook::ReadCooked(data, size, view) || view.kind != cook::Kind::kClump ||
        view.checkSize != check.size() || view.check[0] != check[0]) {
        return false;
    }
    core::ByteReader reader(view.payload, view.payloadSize);
    return model::ReadClumpRecord(reader, record);
}

// The special character's joints keep the glb's order instead of the stock
// one, as its DFF gave them: the ped loader rejects it, and it is planned as
// a clump.
void ReportClumpFallback(const registry::Asset& asset, std::string& error) {
    core::Log("%s: %s; built as a clump", asset.modelName.c_str(), error.c_str());
    error.clear();
}

game::RpClump* BuildFromGlb(const registry::Asset& asset, bool asPed, const model::GlbView& glb,
                            model::ClumpRecord& record, std::string& error) {
    model::GltfDocument document;
    if (!document.Load(asset.glbPath, error, glb)) {
        return nullptr;
    }
    if (asPed) {
        game::RpClump* clump = ped::PlanPedRecord(document, asset.modelName, record, error)
                                   ? model::CreateClumpFromRecord(record, error)
                                   : nullptr;
        if (clump) {
            return clump;
        }
        ReportClumpFallback(asset, error);
        record = {};
    }
    return PlanNamedClump(document, record, error) ? model::CreateClumpFromRecord(record, error)
                                                   : nullptr;
}

}  // namespace

game::RpClump* BuildNamedModel(const registry::Asset& asset, bool asPed, game::RwStream* stream,
                               model::ClumpRecord& record, bool& cooked, std::string& error) {
    const uint8_t* data = nullptr;
    size_t size = 0;
    if (!game::MemoryStreamBytes(stream, data, size)) {
        data = nullptr;
        size = 0;
    }
    if (ReadCookedRecord(data, size, asPed, record)) {
        if (game::RpClump* clump = model::CreateClumpFromRecord(record, error)) {
            cooked = true;
            return clump;
        }
        core::Log("%s: the cooked record does not build (%s); built from the glb",
                  asset.modelName.c_str(), error.c_str());
        error.clear();
    }
    cooked = false;
    record = {};
    const model::GlbView glb =
        cook::IsCooked(data, size) ? model::GlbView{} : model::GlbInBuffer(data, size);
    return BuildFromGlb(asset, asPed, glb, record, error);
}

std::vector<uint8_t> CookedNamedRecord(bool asPed, const model::ClumpRecord& record) {
    std::vector<uint8_t> bytes;
    core::ByteWriter writer(bytes);
    model::WriteClumpRecord(record, writer);
    return cook::WriteCooked(cook::Kind::kClump, CheckOf(asPed), bytes);
}

std::vector<uint8_t> CookNamedRecord(const registry::Asset& asset, bool asPed) {
    model::GltfDocument document;
    model::ClumpRecord record;
    std::string error;
    if (!document.Load(asset.glbPath, error)) {
        return {};
    }
    if (asPed && ped::PlanPedRecord(document, asset.modelName, record, error)) {
        return CookedNamedRecord(asPed, record);
    }
    if (asPed) {
        ReportClumpFallback(asset, error);
        record = {};
    }
    return PlanNamedClump(document, record, error) ? CookedNamedRecord(asPed, record)
                                                   : std::vector<uint8_t>();
}

}  // namespace cutscene
