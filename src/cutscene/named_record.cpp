#include "cutscene/named_record.h"

#include "core/byte_stream.h"
#include "core/log.h"
#include "cutscene/clump_loader.h"
#include "game/rw_api.h"
#include "model/gltf_document.h"
#include "model/record_clump.h"
#include "native/native_file.h"
#include "ped/ped_loader.h"

namespace cutscene {
namespace {

// The check block of a native record: 1 for the ped layout, 0 for a clump.
std::vector<uint8_t> CheckOf(bool asPed) {
    return {static_cast<uint8_t>(asPed ? 1 : 0)};
}

bool ReadNativeRecord(const uint8_t* data, size_t size, bool asPed,
                      model::ClumpRecord& record) {
    native::FileView view;
    const std::vector<uint8_t> check = CheckOf(asPed);
    if (!native::ReadNativeFile(data, size, view) || view.kind != native::Kind::kClump ||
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
                               model::ClumpRecord& record, bool& fromNative, std::string& error) {
    const uint8_t* data = nullptr;
    size_t size = 0;
    if (!game::MemoryStreamBytes(stream, data, size)) {
        data = nullptr;
        size = 0;
    }
    if (ReadNativeRecord(data, size, asPed, record)) {
        if (game::RpClump* clump = model::CreateClumpFromRecord(record, error)) {
            fromNative = true;
            return clump;
        }
        core::Log("%s: the native record does not build (%s); built from the glb",
                  asset.modelName.c_str(), error.c_str());
        error.clear();
    }
    fromNative = false;
    record = {};
    const model::GlbView glb =
        native::IsNativeFile(data, size) ? model::GlbView{} : model::GlbInBuffer(data, size);
    return BuildFromGlb(asset, asPed, glb, record, error);
}

std::vector<uint8_t> NativeNamedRecord(bool asPed, const model::ClumpRecord& record) {
    std::vector<uint8_t> bytes;
    core::ByteWriter writer(bytes);
    model::WriteClumpRecord(record, writer);
    return native::WriteNativeFile(native::Kind::kClump, CheckOf(asPed), bytes);
}

std::vector<uint8_t> BuildNativeNamedRecord(const registry::Asset& asset, bool asPed) {
    model::GltfDocument document;
    model::ClumpRecord record;
    std::string error;
    if (!document.Load(asset.glbPath, error)) {
        return {};
    }
    if (asPed && ped::PlanPedRecord(document, asset.modelName, record, error)) {
        return NativeNamedRecord(asPed, record);
    }
    if (asPed) {
        ReportClumpFallback(asset, error);
        record = {};
    }
    return PlanNamedClump(document, record, error) ? NativeNamedRecord(asPed, record)
                                                   : std::vector<uint8_t>();
}

}  // namespace cutscene
