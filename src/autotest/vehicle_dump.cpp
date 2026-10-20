#include "autotest/vehicle_dump.h"

#include "autotest/clump_dump.h"
#include "autotest/collision_dump.h"
#include "autotest/dump_text.h"
#include "autotest/txd_dump.h"
#include "core/log.h"
#include "core/module.h"
#include "game/addresses.h"
#include "game/debug_addresses.h"
#include "game/game_api.h"
#include "game/rw_api.h"

#include <cstring>

namespace autotest {
namespace {

constexpr uint8_t k2dEffectLight = 0;

template <typename T>
T Read(const uint8_t* base, size_t offset) {
    T value{};
    std::memcpy(&value, base + offset, sizeof(T));
    return value;
}

const char* TextureName(const uint8_t* effect, size_t offset) {
    const auto* texture = Read<const game::RwTexture*>(effect, offset);
    return texture ? texture->name : "-";
}

std::string EffectLine(const uint8_t* effect) {
    const game::RwV3d position = Read<game::RwV3d>(effect, 0);
    const uint8_t type = effect[game::k2dEffectType];
    std::string line = Format("2dfx type=%u pos=", type) + ExactVector(position);
    if (type != k2dEffectLight) {
        return line;
    }
    const uint8_t* c = effect + game::kLightColour;
    line += Format(" rgba=%u,%u,%u,%u dist=", c[0], c[1], c[2], c[3]);
    for (size_t i = 0; i < 4; ++i) {
        line += (i ? "," : "") + Exact(Read<float>(effect, game::kLightDistances + i * 4));
    }
    const uint8_t* b = effect + game::kLightBytes;
    line += Format(" flags=0x%04X flash=%u refl=%u flare=%u shadow=%u,%d dir=%d,%d,%d",
                   Read<uint16_t>(effect, game::kLightFlags), b[0], b[1], b[2], b[3],
                   static_cast<int8_t>(b[4]), static_cast<int8_t>(b[5]),
                   static_cast<int8_t>(b[6]), static_cast<int8_t>(b[7]));
    return line + Format(" corona=%s shadowtex=%s", TextureName(effect, game::kLightCoronaTexture),
                         TextureName(effect, game::kLightShadowTexture));
}

Lines EffectLines(void* modelInfo) {
    const uint8_t count = game::Model2dfxCount(modelInfo);
    Lines lines = {Format("2dfx count=%u", count)};
    for (uint8_t i = 0; i < count; ++i) {
        const uint8_t* effect = game::Model2dEffect(modelInfo, i);
        lines.push_back(effect ? EffectLine(effect) : "2dfx missing");
    }
    return lines;
}

Lines ColourLines(void* modelInfo) {
    const auto* base = static_cast<const uint8_t*>(modelInfo);
    const uint8_t count = base[game::kVehicleNumColours];
    Lines lines = {Format("colours count=%u", count)};
    for (uint8_t i = 0; i < count && i < game::kVehicleColourSlots; ++i) {
        const uint8_t* colours = base + game::kVehicleColours + i;
        lines.push_back(Format("colours %u: %u,%u,%u,%u", i, colours[0],
                               colours[game::kVehicleColourSlots],
                               colours[2 * game::kVehicleColourSlots],
                               colours[3 * game::kVehicleColourSlots]));
    }
    return lines;
}

Lines StructureLines(void* modelInfo) {
    const auto* base = static_cast<const uint8_t*>(modelInfo);
    Lines lines = {Format("doors=%u", base[game::kVehicleNumDoors])};
    const auto* structure = Read<const uint8_t*>(base, game::kVehicleStructure);
    if (!structure) {
        return lines;
    }
    lines.push_back(Format("extras=%u damageable=0x%08X", structure[game::kStructNumExtras],
                           Read<uint32_t>(structure, game::kStructDamageableMask)));
    for (size_t i = 0; i < game::kStructDummyCount; ++i) {
        lines.push_back(Format("dummy %u ", static_cast<unsigned>(i)) +
                        ExactVector(Read<game::RwV3d>(structure, i * sizeof(game::RwV3d))));
    }
    for (size_t i = 0; i < game::kStructUpgradeCount; ++i) {
        const uint8_t* upgrade = structure + game::kStructUpgrades + i * game::kUpgradeSize;
        // CVehicleStructure's constructor only sets the parent to -1; the game
        // never reads the position of such a slot, whose memory holds whatever
        // the heap left there.
        const int32_t parent = Read<int32_t>(upgrade, game::kUpgradeParent);
        if (parent < 0) {
            lines.push_back(Format("upgrade %u unused", static_cast<unsigned>(i)));
            continue;
        }
        const game::RwV3d imaginary = Read<game::RwV3d>(upgrade, game::kUpgradeRotation);
        const float real = Read<float>(upgrade, game::kUpgradeRotation + sizeof(game::RwV3d));
        lines.push_back(Format("upgrade %u ", static_cast<unsigned>(i)) +
                        ExactVector(Read<game::RwV3d>(upgrade, 0)) +
                        " rot=" + ExactVector(imaginary) + "," + Exact(real) +
                        Format(" parent=%d", parent));
    }
    for (uint8_t i = 0; i < structure[game::kStructNumExtras]; ++i) {
        const auto* atomic = Read<const game::RpAtomic*>(
            structure, game::kStructExtras + i * sizeof(game::RpAtomic*));
        lines.push_back(Format("extra %u", i));
        if (atomic) {
            Indent(lines, DetachedAtomicBlock(atomic), "  ");
        }
    }
    return lines;
}

}  // namespace

void DumpVehicleModel(int32_t modelId, const char* source) {
    void* modelInfo = game::ModelInfo(modelId);
    game::RpClump* clump = modelInfo ? game::ModelClump(modelInfo) : nullptr;
    if (modelInfo && core::EnvironmentFlag(L"RESOURCESYSTEM_AUTOTEST_MODEL_TYPES")) {
        core::Log("autotest: model %d native vehicle type %d clump %s", modelId,
                  game::VehicleType(modelInfo), clump ? "loaded" : "missing");
    }
    core::Log("--- dump begin: model %d ---", modelId);
    if (!clump) {
        core::Log("model %d is not loaded", modelId);
        core::Log("--- dump end ---");
        return;
    }
    core::Log("source %s", source);
    Emit(FrameBlock(static_cast<game::RwFrame*>(clump->object.parent)));
    Emit(ClumpAtomicOrder(clump));
    Emit(StructureLines(modelInfo));
    Emit(ColourLines(modelInfo));
    Emit(EffectLines(modelInfo));
    Emit(CollisionBlock(game::ModelColModel(modelInfo)));
    Emit(DictionaryBlock("txd", game::ModelTxdIndex(modelInfo)));
    Emit(TxdUsersLines(game::ModelTxdIndex(modelInfo)));
    for (const int32_t slot : RemapTxdSlots(modelId)) {
        Emit(DictionaryBlock("remap", slot));
    }
    core::Log("--- dump end ---");
}

std::vector<int32_t> RemapTxdSlots(int32_t modelId) {
    std::vector<int32_t> slots;
    const auto* base = static_cast<const uint8_t*>(game::ModelInfo(modelId));
    for (size_t i = 0; base && i < game::kVehicleRemapCount; ++i) {
        const int16_t slot = Read<int16_t>(base, game::kVehicleRemapTxds + i * sizeof(int16_t));
        if (slot >= 0) {
            slots.push_back(slot);
        }
    }
    return slots;
}

}  // namespace autotest
