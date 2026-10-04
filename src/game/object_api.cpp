#include "game/object_api.h"

#include "core/patch.h"
#include "game/addresses.h"
#include "game/rw_api.h"

#include <cstring>

namespace game {
namespace {

using PluginStreamRead = RwStream*(RwStream*, int32_t, void*, int32_t, int32_t);

template <typename Signature>
Signature* At(ObjectFunction function) {
    return reinterpret_cast<Signature*>(kObjectFunctions[function].address);
}

// CPool<TxdDef>: objects, byte map (bit 7 set = free slot), size; TxdDef:
// RwTexDictionary*, refs, parent index, name hash.
struct TxdPool {
    uint8_t* objects;
    uint8_t* byteMap;
    int32_t size;
};
constexpr size_t kTxdDefSize = 0xC;
constexpr size_t kTxdDefParent = 0x6;
constexpr uint8_t kPoolSlotFree = 0x80;

int32_t Global(uintptr_t address) {
    return *reinterpret_cast<const int32_t*>(address);
}

// Runs a plugin stream reader over a memory stream holding `data`.
void ReadPlugin(ObjectFunction reader, void* object, uintptr_t offsetGlobal, const void* data,
                uint32_t length) {
    RwMemory memory = {static_cast<const uint8_t*>(data), length};
    RwStream* stream = RwStreamOpen(kStreamMemory, kStreamRead, &memory);
    if (!stream) {
        return;
    }
    At<PluginStreamRead>(reader)(stream, static_cast<int32_t>(length), object,
                                 Global(offsetGlobal), sizeof(void*));
    RwStreamClose(stream, &memory);
}

}  // namespace

bool VerifyObjectSites() {
    bool allMatch = true;
    for (const core::CodeSite& site : kObjectFunctions) {
        allMatch = core::VerifySite(site) && allMatch;
    }
    return allMatch;
}

uint8_t ModelType(void* modelInfo) {
    using GetModelType = uint8_t(__thiscall*)(void*);
    const uintptr_t vtable = *static_cast<uintptr_t*>(modelInfo);
    const auto getType = *reinterpret_cast<GetModelType*>(vtable + kModelInfoGetModelType);
    return getType(modelInfo);
}

uint32_t ModelKey(void* modelInfo) {
    uint32_t key = 0;
    std::memcpy(&key, static_cast<const uint8_t*>(modelInfo) + kModelInfoKey, sizeof(key));
    return key;
}

bool IsDamageAtomicModel(void* modelInfo) {
    using AsDamageAtomic = void*(__thiscall*)(void*);
    const uintptr_t vtable = *static_cast<uintptr_t*>(modelInfo);
    const auto cast = *reinterpret_cast<AsDamageAtomic*>(vtable + kModelInfoAsDamageAtomic);
    return cast(modelInfo) != nullptr;
}

bool UsesCommonVehicleTxd(void* modelInfo) {
    const auto* flags = static_cast<const uint8_t*>(modelInfo) + kModelInfoFlagsHigh;
    return (*flags & kModelInfoCommonVehicleTxd) != 0;
}

uint32_t UppercaseKey(const char* name) {
    return At<uint32_t(const char*)>(kGetUppercaseKey)(name);
}

void SetRelatedModelInfo(int32_t modelId, RpAtomic* atomic, RpClump* clump) {
    *reinterpret_cast<int32_t*>(kAtomicModelId) = modelId;
    At<RpAtomic*(RpAtomic*, void*)>(kSetRelatedModelInfo)(atomic, clump);
}

void ReadBreakablePlugin(RpGeometry* geometry, const void* data, uint32_t length) {
    ReadPlugin(kBreakableStreamRead, geometry, kBreakablePluginOffset, data, length);
}

void ReadPipelinePlugin(RpAtomic* atomic, const void* data, uint32_t length) {
    ReadPlugin(kPipelineStreamRead, atomic, kPipelinePluginOffset, data, length);
}

uint32_t AtomicPipelineId(RpAtomic* atomic) {
    return At<uint32_t(RpAtomic*)>(kGetPipelineId)(atomic);
}

void* ReadUvAnimation(const void* data, uint32_t length) {
    RwMemory memory = {static_cast<const uint8_t*>(data), length};
    RwStream* stream = RwStreamOpen(kStreamMemory, kStreamRead, &memory);
    if (!stream) {
        return nullptr;
    }
    void* animation = At<void*(RwStream*)>(kAnimationStreamRead)(stream);
    RwStreamClose(stream, &memory);
    return animation;
}

void* CreateUvAnimationPlaceholder(const char* name) {
    return At<void*(const char*)>(kUvAnimPlaceholder)(name);
}

void SetMaterialUvAnimation(RpMaterial* material, void* animation, uint32_t slot) {
    At<RpMaterial*(RpMaterial*, void*, uint32_t)>(kMaterialSetUvAnim)(material, animation, slot);
}

void ReleaseUvAnimation(void* animation) {
    At<int32_t(void*)>(kUvAnimDestroy)(animation);
}

bool MaterialHasUvAnimation(const RpMaterial* material) {
    return At<int32_t(const RpMaterial*)>(kMaterialUvAnimExists)(material) != 0;
}

int32_t TxdParentSlot(int32_t index) {
    const TxdPool* pool = *reinterpret_cast<TxdPool* const*>(kTxdPool);
    if (!pool || index < 0 || index >= pool->size || (pool->byteMap[index] & kPoolSlotFree)) {
        return -1;
    }
    int16_t parent = -1;
    std::memcpy(&parent, pool->objects + static_cast<size_t>(index) * kTxdDefSize + kTxdDefParent,
                sizeof(parent));
    return parent;
}

}  // namespace game
