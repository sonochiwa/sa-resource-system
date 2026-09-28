#include "model/record_clump.h"

#include "game/game_api.h"
#include "game/rw_api.h"
#include "model/clump_builder.h"
#include "model/geometry_builder.h"

#include <vector>

namespace model {
namespace {

void ReleaseGeometries(std::vector<AtomicSpec>& atomics) {
    for (const AtomicSpec& atomic : atomics) {
        game::RpGeometryDestroy(atomic.geometry);
    }
    atomics.clear();
}

game::RpGeometry* CreateRecordGeometry(const AtomicRecord& atomic, std::string& error) {
    const GeometryRecord& record = atomic.geometry;
    game::RpGeometry* geometry = CreateGeometry(record.mesh, record.materials, error);
    if (!geometry) {
        return nullptr;
    }
    if (!record.effects.empty()) {
        game::Read2dEffectPlugin(geometry, record.effects.data(),
                                 static_cast<uint32_t>(record.effects.size()));
    }
    if (!record.skin.empty()) {
        game::ReadSkinPlugin(geometry, record.skin.data(),
                             static_cast<uint32_t>(record.skin.size()));
    }
    if (atomic.skinned && !game::RpSkinGeometryGetSkin(geometry)) {
        game::RpGeometryDestroy(geometry);
        error = "the skin plugin rejected the skin data";
        return nullptr;
    }
    return geometry;
}

}  // namespace

game::RpClump* CreateClumpFromRecord(const ClumpRecord& record, std::string& error) {
    std::vector<AtomicSpec> atomics;
    for (const AtomicRecord& atomic : record.atomics) {
        game::RpGeometry* geometry = CreateRecordGeometry(atomic, error);
        if (!geometry) {
            ReleaseGeometries(atomics);
            return nullptr;
        }
        AtomicSpec spec = {atomic.frame, geometry, atomic.matFx};
        spec.skinned = atomic.skinned;
        spec.pipeline = atomic.pipeline;
        atomics.push_back(spec);
    }
    return CreateClump(record.frames, atomics);
}

}  // namespace model
