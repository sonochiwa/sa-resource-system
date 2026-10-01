#include "model/clump_builder.h"

#include "core/log.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "game/plugin_types.h"
#include "game/rw_api.h"

namespace model {
namespace {

void SetMatrix(game::RwMatrix& matrix, const Mat4& local) {
    const float* m = local.m;
    matrix.right = {m[0], m[1], m[2]};
    matrix.up = {m[4], m[5], m[6]};
    matrix.at = {m[8], m[9], m[10]};
    matrix.pos = {m[12], m[13], m[14]};
    matrix.flags = StreamMatrixFlags(local);
}

void ReleaseGeometries(const std::vector<AtomicSpec>& atomics, size_t from) {
    for (size_t i = from; i < atomics.size(); ++i) {
        game::RpGeometryDestroy(atomics[i].geometry);
    }
}

bool CreateFrames(game::RpClump* clump, const std::vector<FrameSpec>& frames,
                  std::vector<game::RwFrame*>& created) {
    for (const FrameSpec& spec : frames) {
        game::RwFrame* frame = game::RwFrameCreate();
        if (!frame) {
            return false;
        }
        SetMatrix(frame->modelling, spec.local);
        game::SetFrameName(frame, spec.name.c_str());
        if (!spec.hanim.empty()) {
            game::ReadHAnimPlugin(frame, spec.hanim.data(),
                                  static_cast<uint32_t>(spec.hanim.size()));
        }
        if (spec.parent < 0) {
            clump->object.parent = frame;
        } else {
            game::RwFrameAddChild(created[static_cast<size_t>(spec.parent)], frame);
        }
        game::RwFrameUpdateObjects(frame);
        created.push_back(frame);
    }
    return true;
}

}  // namespace

game::RpClump* CreateClump(const std::vector<FrameSpec>& frames,
                           const std::vector<AtomicSpec>& atomics) {
    game::RpClump* clump = game::RpClumpCreate();
    std::vector<game::RwFrame*> created;
    if (!clump || frames.empty() || frames.front().parent >= 0 ||
        !CreateFrames(clump, frames, created)) {
        core::Log("frame creation failed");
        ReleaseGeometries(atomics, 0);
        if (clump) {
            game::RpClumpDestroy(clump);
        }
        return nullptr;
    }

    for (size_t i = 0; i < atomics.size(); ++i) {
        game::RpAtomic* atomic = game::RpAtomicCreate();
        if (!atomic) {
            core::Log("atomic creation failed");
            ReleaseGeometries(atomics, i);
            game::RpClumpDestroy(clump);
            return nullptr;
        }
        game::RpAtomicSetFrame(atomic, created[static_cast<size_t>(atomics[i].frame)]);
        game::RpAtomicSetGeometry(atomic, atomics[i].geometry, 0);
        game::RpGeometryDestroy(atomics[i].geometry);
        if (atomics[i].matFx) {
            game::RpMatFXAtomicEnableEffects(atomic);
        }
        if (atomics[i].pipeline != 0) {
            game::ReadPipelinePlugin(atomic, &atomics[i].pipeline, sizeof(atomics[i].pipeline));
        }
        if (atomics[i].skinned) {
            game::RpSkinAtomicSetType(atomic, atomics[i].matFx ? game::kSkinTypeMatFx
                                                               : game::kSkinTypeGeneric);
        }
        if (atomics[i].pipeline != 0) {
            game::ReadPipelinePlugin(atomic, &atomics[i].pipeline, sizeof(uint32_t));
        }
        game::RpClumpAddAtomic(clump, atomic);
    }
    game::RwFrameUpdateObjects(created.front());
    return clump;
}

}  // namespace model
