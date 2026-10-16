#include "autotest/cutscene_dump.h"

#include "autotest/dump_text.h"
#include "autotest/ped_dump.h"
#include "core/log.h"
#include "cutscene/cutscene_files.h"
#include "cutscene/named_models.h"
#include "game/cutscene_addresses.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "ped/ped_loader.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>

namespace autotest {
namespace {

constexpr uint32_t kFnvOffset = 2166136261u;
constexpr uint32_t kFnvPrime = 16777619u;
// Floats per count of each camera path (position, target, then the others).
constexpr size_t kPathStrides[game::kCameraPathCount] = {4, 4, 10, 10};

template <typename T>
const T& At(uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

std::string Text(uintptr_t address, size_t size) {
    const char* text = reinterpret_cast<const char*>(address);
    return std::string(text, strnlen(text, size));
}

std::string VectorAt(uintptr_t address) {
    const float* v = reinterpret_cast<const float*>(address);
    return Exact(v[0]) + " " + Exact(v[1]) + " " + Exact(v[2]);
}

Lines ObjectLines() {
    const int32_t count = At<int32_t>(game::kCutsceneLoadObjectCount);
    Lines lines = {Format("objects %d created %d", count,
                          At<int32_t>(game::kCutsceneCreatedObjects))};
    for (int32_t i = 0; i < count; ++i) {
        const size_t name = static_cast<size_t>(i) * game::kCutsceneNameLength;
        lines.push_back(Format("  object %d model %d%s ", i,
                               At<int32_t>(game::kCutsceneModelIndices + 4 * i),
                               At<bool>(game::kCutsceneRepeatObject + i) ? " repeat" : "") +
                        Text(game::kCutsceneLoadObjectNames + name, game::kCutsceneNameLength) +
                        " anim " +
                        Text(game::kCutsceneLoadAnimNames + name, game::kCutsceneNameLength));
    }
    return lines;
}

Lines ScriptLines() {
    Lines lines;
    const int32_t texts = At<int32_t>(game::kCutsceneTextCount);
    lines.push_back(Format("texts %d", texts));
    for (int32_t i = 0; i < texts; ++i) {
        lines.push_back(Format("  text %d at %d for %d ", i,
                               At<int32_t>(game::kCutsceneTextStarts + 4 * i),
                               At<int32_t>(game::kCutsceneTextDurations + 4 * i)) +
                        Text(game::kCutsceneTextKeys + i * game::kCutsceneTextKeyLength,
                             game::kCutsceneTextKeyLength));
    }
    const uint32_t uncompressed = At<uint32_t>(game::kCutsceneUncompressedCount);
    lines.push_back(Format("uncompressed %u", uncompressed));
    for (uint32_t i = 0; i < uncompressed; ++i) {
        lines.push_back("  " + Text(game::kCutsceneUncompressedNames +
                                        i * game::kCutsceneNameLength,
                                    game::kCutsceneNameLength));
    }
    const int32_t attachments = At<int32_t>(game::kCutsceneAttachCount);
    lines.push_back(Format("attachments %d", attachments));
    for (int32_t i = 0; i < attachments; ++i) {
        const auto* a = reinterpret_cast<const int32_t*>(game::kCutsceneAttachments + 12 * i);
        lines.push_back(Format("  object %d to object %d bone %d", a[0], a[1], a[2]));
    }
    const uint32_t hidden = At<uint32_t>(game::kCutsceneHiddenCount);
    lines.push_back(Format("removed %u", hidden));
    for (uint32_t i = 0; i < hidden; ++i) {
        const uintptr_t item = game::kCutsceneHiddenItems + i * game::kCutsceneHiddenItemSize;
        lines.push_back("  " + VectorAt(item) + " " + Text(item + 12, game::kCutsceneNameLength));
    }
    const uint32_t effects = At<uint32_t>(game::kCutsceneEffectCount);
    lines.push_back(Format("effects %u", effects));
    for (uint32_t i = 0; i < effects; ++i) {
        const uintptr_t effect = game::kCutsceneEffects + i * game::kCutsceneEffectSize;
        lines.push_back("  " + Text(effect, 32) +
                        Format(" %d-%d object %d ", At<int32_t>(effect + 0x24),
                               At<int32_t>(effect + 0x28), At<int32_t>(effect + 0x2C)) +
                        Text(effect + 0x30, 32) + " at " + VectorAt(effect + 0x50) + " dir " +
                        VectorAt(effect + 0x5C));
    }
    return lines;
}

Lines CameraLines() {
    Lines lines;
    for (size_t path = 0; path < game::kCameraPathCount; ++path) {
        const auto* values = At<const float*>(game::kTheCamera + game::kCameraPathArrays +
                                              path * sizeof(float*));
        if (!values) {
            lines.push_back(Format("camera path %u none", static_cast<unsigned>(path)));
            continue;
        }
        const size_t count = static_cast<size_t>(values[0]);
        uint32_t hash = kFnvOffset;
        for (size_t i = 1; i <= count * kPathStrides[path]; ++i) {
            const std::string value = Exact(values[i]);
            for (const char c : value) {
                hash = (hash ^ static_cast<uint8_t>(c)) * kFnvPrime;
            }
        }
        lines.push_back(Format("camera path %u count %u hash %08X", static_cast<unsigned>(path),
                               static_cast<unsigned>(count), hash));
    }
    return lines;
}

Lines PipelineLines(int32_t modelId) {
    void* modelInfo = game::ModelInfo(modelId);
    game::RpClump* clump = modelInfo ? game::ModelClump(modelInfo) : nullptr;
    Lines lines;
    if (!clump) {
        return lines;
    }
    for (const game::RwLLLink* link = clump->atomicList.link.next;
         link != &clump->atomicList.link; link = link->next) {
        const auto* stored = reinterpret_cast<const game::RpAtomic*>(
            reinterpret_cast<const uint8_t*>(link) - offsetof(game::RpAtomic, inClumpLink));
        auto* atomic = const_cast<game::RpAtomic*>(stored);
        const auto* frame = static_cast<const game::RwFrame*>(atomic->object.parent);
        lines.push_back(Format("atomic on '%s' pipeline 0x%08X",
                               frame ? game::FrameName(frame) : "-",
                               game::AtomicPipelineId(atomic)));
    }
    std::sort(lines.begin(), lines.end());
    return lines;
}

}  // namespace

void DumpCutscene(const char* name) {
    const cutscene::FileSources sources = cutscene::LastFileSources();
    core::Log("--- cutscene begin: %s ---", name);
    core::Log("files cut=%s ifp=%s dat=%s", sources.cut.c_str(), sources.ifp.c_str(),
              sources.dat.c_str());
    core::Log("offset %s", VectorAt(game::kCutsceneOffset).c_str());
    core::Log("animations %s, camera paths %s",
              At<bool>(game::kCutsceneAnimLoaded) ? "loaded" : "absent",
              At<bool>(game::kCutsceneDataFileLoaded) ? "loaded" : "absent");
    Emit(ObjectLines());
    Emit(ScriptLines());
    Emit(CameraLines());
    core::Log("--- cutscene end ---");
}

void DumpNamedModel(const char* label, int32_t modelId) {
    core::Log("autotest: named %s in model %d", label, modelId);
    const bool built = cutscene::LoadedByName(modelId) || ped::LoadedFromAsset(modelId);
    DumpPedModel(modelId, built ? "glb" : "dff");
    Emit(PipelineLines(modelId));
    core::Log("autotest: named model end");
}

}  // namespace autotest
