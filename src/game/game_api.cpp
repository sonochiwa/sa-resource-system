#include "game/game_api.h"

#include "game/addresses.h"
#include "game/cutscene_addresses.h"
#include "game/rw_api.h"

#include <cstring>

namespace game {
namespace {

constexpr int32_t kModelInfoCount = 20000;
constexpr size_t kNodeNameLength = 23;
constexpr uint8_t kPoolSlotFree = 0x80;

// CPool<TxdDef>: objects, byte map (bit 7 set = free slot), size.
struct TxdPool {
    uint8_t* objects;
    uint8_t* byteMap;
    int32_t size;
};

// TxdDef: RwTexDictionary*, refs, parent index, name hash.
struct TxdDef {
    RwTexDictionary* dictionary;
    int16_t refs;
    int16_t parentIndex;
    uint32_t hash;
};
static_assert(sizeof(TxdDef) == 0xC);

using PluginStreamRead = RwStream*(RwStream*, int32_t, void*, int32_t, int32_t);

template <typename Signature>
Signature* At(GameFunction function) {
    return reinterpret_cast<Signature*>(kGameFunctions[function].address);
}

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

int32_t Global(uintptr_t address) {
    return *reinterpret_cast<const int32_t*>(address);
}

TxdDef* TxdSlot(int32_t index) {
    const TxdPool* pool = *reinterpret_cast<TxdPool* const*>(kTxdPool);
    if (!pool || index < 0 || index >= pool->size || (pool->byteMap[index] & kPoolSlotFree)) {
        return nullptr;
    }
    return reinterpret_cast<TxdDef*>(pool->objects) + index;
}

// CBaseModelInfo::GetModelType, a virtual function.
uint8_t ModelType(void* modelInfo) {
    using GetModelType = uint8_t(__thiscall*)(void*);
    const uintptr_t vtable = Field<uintptr_t>(modelInfo, 0);
    const auto getType = *reinterpret_cast<GetModelType*>(vtable + kModelInfoGetModelType);
    return getType(modelInfo);
}

// Runs a plugin stream reader over a memory stream holding `data`. A zero
// offsetGlobal stands for a plugin that keeps no data in the object.
void ReadPlugin(GameFunction reader, void* object, uintptr_t offsetGlobal, const void* data,
                uint32_t length) {
    RwMemory memory = {static_cast<const uint8_t*>(data), length};
    RwStream* stream = RwStreamOpen(kStreamMemory, kStreamRead, &memory);
    if (!stream) {
        return;
    }
    const int32_t offset = offsetGlobal != 0 ? Global(offsetGlobal) : 0;
    At<PluginStreamRead>(reader)(stream, static_cast<int32_t>(length), object, offset,
                                 offsetGlobal != 0 ? 4 : 0);
    RwStreamClose(stream, &memory);
}

}  // namespace

void* ModelInfo(int32_t modelId) {
    if (modelId < 0 || modelId >= kModelInfoCount) {
        return nullptr;
    }
    return reinterpret_cast<void* const*>(kModelInfoPointers)[modelId];
}

bool IsVehicleModel(void* modelInfo) {
    return ModelType(modelInfo) == kModelInfoTypeVehicle;
}

int16_t ModelTxdIndex(void* modelInfo) {
    return Field<int16_t>(modelInfo, kModelInfoTxdIndex);
}

int32_t VehicleType(void* modelInfo) {
    return Field<int32_t>(modelInfo, kVehicleType);
}

RpClump* ModelClump(void* modelInfo) {
    return Field<RpClump*>(modelInfo, kModelInfoRwObject);
}

uint16_t ModelRefCount(void* modelInfo) {
    return Field<uint16_t>(modelInfo, kModelInfoRefCount);
}

const uint8_t* ModelColModel(void* modelInfo) {
    return Field<const uint8_t*>(modelInfo, kModelInfoColModel);
}

uint8_t Model2dfxCount(void* modelInfo) {
    return Field<uint8_t>(modelInfo, kModelInfo2dfxCount);
}

const uint8_t* Model2dEffect(void* modelInfo, int32_t index) {
    using Get2dEffect = const uint8_t*(__thiscall*)(void*, int32_t);
    return reinterpret_cast<Get2dEffect>(kAutotestSites[kGet2dEffect].address)(modelInfo, index);
}

int16_t RemapTxdSlot(void* modelInfo, size_t index) {
    return Field<int16_t>(modelInfo, kVehicleRemapTxds + index * sizeof(int16_t));
}

void SetRemapTxdSlot(void* modelInfo, size_t index, int16_t slot) {
    Field<int16_t>(modelInfo, kVehicleRemapTxds + index * sizeof(int16_t)) = slot;
}

void SetVehicleColours(void* modelInfo, const uint8_t (*combinations)[4], size_t count) {
    for (size_t i = 0; i < count && i < kVehicleColourSlots; ++i) {
        for (size_t slot = 0; slot < 4; ++slot) {
            Field<uint8_t>(modelInfo, kVehicleColours + slot * kVehicleColourSlots + i) =
                combinations[i][slot];
        }
    }
    Field<uint8_t>(modelInfo, kVehicleNumColours) =
        static_cast<uint8_t>(count < kVehicleColourSlots ? count : kVehicleColourSlots);
}

void SetVehicleDoorCount(void* modelInfo, uint8_t doors) {
    Field<uint8_t>(modelInfo, kVehicleNumDoors) = doors;
}

void SetModelClump(void* modelInfo, RpClump* clump) {
    using SetClump = void(__thiscall*)(void*, RpClump*);
    const uintptr_t vtable = Field<uintptr_t>(modelInfo, 0);
    const auto setClump = *reinterpret_cast<SetClump*>(vtable + kModelInfoSetClump);
    setClump(modelInfo, clump);
}

RwTexDictionary* TxdDictionary(int32_t index) {
    const TxdDef* slot = TxdSlot(index);
    return slot ? slot->dictionary : nullptr;
}

int16_t TxdRefCount(int32_t index) {
    const TxdDef* slot = TxdSlot(index);
    return slot ? slot->refs : 0;
}

void UseCommonVehicleTexDictionary() {
    At<void()>(kUseCommonVehicleTexDictionary)();
}

void StopUsingCommonVehicleTexDictionary() {
    At<void()>(kStopUsingCommonVehicleTexDictionary)();
}

void ReadVehicleCollision(void* modelInfo, const void* data, uint32_t length) {
    At<void(void*)>(kCollisionSetModelInfo)(modelInfo);
    ReadPlugin(kClumpCollisionStreamRead, nullptr, 0, data, length);
    At<void(void*)>(kCollisionSetModelInfo)(nullptr);
}

void ReadReflectionPlugin(RpMaterial* material, const void* data, uint32_t length) {
    ReadPlugin(kEnvMatStreamRead, material, kEnvMapPluginOffset, data, length);
}

void ReadSpecularPlugin(RpMaterial* material, const void* data, uint32_t length) {
    ReadPlugin(kSpecMatStreamRead, material, kSpecMapPluginOffset, data, length);
}

void ReadNightColourPlugin(RpGeometry* geometry, const void* data, uint32_t length) {
    ReadPlugin(kExtraVertColourStreamRead, geometry, kNightColourPluginOffset, data, length);
}

void Read2dEffectPlugin(RpGeometry* geometry, const void* data, uint32_t length) {
    ReadPlugin(k2dEffectStreamRead, geometry, k2dEffectPluginOffset, data, length);
}

// The plugin slot holds a pointer to a block that starts with the count.
uint32_t Geometry2dfxCount(const RpGeometry* geometry) {
    const auto* block = Field<const uint32_t*>(const_cast<RpGeometry*>(geometry),
                                               static_cast<size_t>(Global(k2dEffectPluginOffset)));
    return block ? *block : 0;
}

RwTexDictionary* VehicleTxd() {
    return *reinterpret_cast<RwTexDictionary* const*>(kVehicleTxd);
}

void SetFrameName(RwFrame* frame, const char* name) {
    char* storage = &Field<char>(frame, static_cast<size_t>(Global(kNodeNamePluginOffset)));
    std::strncpy(storage, name, kNodeNameLength);
    storage[kNodeNameLength] = '\0';
}

const char* FrameName(const RwFrame* frame) {
    return &Field<char>(const_cast<RwFrame*>(frame),
                        static_cast<size_t>(Global(kNodeNamePluginOffset)));
}

int32_t FrameHierarchyId(RwFrame* frame) {
    return At<int32_t(RwFrame*)>(kGetFrameHierarchyId)(frame);
}

uint16_t AtomicVisibilityFlags(const RpAtomic* atomic) {
    const size_t offset = static_cast<size_t>(Global(kAtomicVisibilityOffset));
    return Field<uint16_t>(const_cast<RpAtomic*>(atomic), offset + 2);
}

bool MaterialReflection(const RpMaterial* material, ReflectionData& data) {
    const size_t offset = static_cast<size_t>(Global(kEnvMapPluginOffset));
    const uint8_t* stored = Field<uint8_t*>(const_cast<RpMaterial*>(material), offset);
    if (!stored) {
        return false;
    }
    std::memcpy(&data, stored, sizeof(data));
    return true;
}

bool MaterialSpecular(const RpMaterial* material, float& specularity, const RwTexture*& texture) {
    struct SpecularData {
        float specularity;
        RwTexture* texture;
    };
    const size_t offset = static_cast<size_t>(Global(kSpecMapPluginOffset));
    const SpecularData* stored = Field<SpecularData*>(const_cast<RpMaterial*>(material), offset);
    if (!stored) {
        return false;
    }
    specularity = stored->specularity;
    texture = stored->texture;
    return true;
}

void RequestModel(int32_t modelId, int32_t flags) {
    At<void(int32_t, int32_t)>(kRequestModel)(modelId, flags);
}

void LoadAllRequestedModels(bool onlyPriority) {
    At<void(bool)>(kLoadAllRequestedModels)(onlyPriority);
}

void SetModelIsDeletable(int32_t modelId) {
    At<void(int32_t)>(kSetModelIsDeletable)(modelId);
}

void RemoveModel(int32_t modelId) {
    reinterpret_cast<void(__cdecl*)(int32_t)>(kAutotestSites[kRemoveModel].address)(modelId);
}

bool IsPedModel(void* modelInfo) {
    return ModelType(modelInfo) == kModelInfoTypePed;
}

void ReadHAnimPlugin(RwFrame* frame, const void* data, uint32_t length) {
    ReadPlugin(kHAnimFrameStreamRead, frame, kHAnimFramePluginOffset, data, length);
}

void ReadSkinPlugin(RpGeometry* geometry, const void* data, uint32_t length) {
    ReadPlugin(kSkinGeometryStreamRead, geometry, kSkinGeometryPluginOffset, data, length);
}

void SetAtomicPipeline(RpAtomic* atomic, uint32_t pipeline) {
    reinterpret_cast<void(__cdecl*)(RpAtomic*, uint32_t)>(kSetPipelineId.address)(atomic, pipeline);
}

int32_t FrameBoneId(const RwFrame* frame) {
    const size_t offset = static_cast<size_t>(Global(kHAnimFramePluginOffset));
    return Field<int32_t>(const_cast<RwFrame*>(frame), offset);
}

RpHAnimHierarchy* FrameHierarchy(const RwFrame* frame) {
    const size_t offset = static_cast<size_t>(Global(kHAnimFramePluginOffset));
    return Field<RpHAnimHierarchy*>(const_cast<RwFrame*>(frame), offset + sizeof(int32_t));
}

uint8_t* LockRasterForRead(RwRaster* raster, int32_t level) {
    using Lock = uint8_t*(__cdecl*)(RwRaster*, uint8_t, int32_t);
    return reinterpret_cast<Lock>(kAutotestSites[kRasterLock].address)(
        raster, static_cast<uint8_t>(level), kRasterLockRead);
}

void UnlockRaster(RwRaster* raster) {
    reinterpret_cast<RwRaster*(__cdecl*)(RwRaster*)>(kAutotestSites[kRasterUnlock].address)(raster);
}

uint32_t RasterDirect3DFormat(const RwRaster* raster) {
    const auto* extension = reinterpret_cast<const uint8_t*>(raster) + Global(kD3D9RasterExtOffset);
    return *reinterpret_cast<const uint32_t*>(extension + kD3D9RasterFormat);
}

}  // namespace game
