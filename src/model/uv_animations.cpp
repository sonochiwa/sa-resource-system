#include "model/uv_animations.h"
#include "core/log.h"
#include "game/object_api.h"
#include "game/plugin_types.h"
#include "game/rw_api.h"

namespace model {

bool AttachUvAnimations(const UvAnimationSlots& slots, game::RpMaterial* target) {
    bool attached = false;
    for (size_t slot = 0; slot < slots.size() && slot < kUvAnimationSlots; ++slot) {
        const UvAnimationSlot& entry = slots[slot];
        if (entry.stream.empty() && entry.placeholder.empty()) {
            continue;
        }
        void* animation =
            entry.stream.empty()
                ? game::CreateUvAnimationPlaceholder(entry.placeholder.c_str())
                : game::ReadUvAnimation(entry.stream.data(),
                                        static_cast<uint32_t>(entry.stream.size()));
        if (!animation) {
            core::Log("UV animation %u of a material cannot be read",
                      static_cast<unsigned>(slot));
            continue;
        }
        game::SetMaterialUvAnimation(target, animation, static_cast<uint32_t>(slot));
        game::ReleaseUvAnimation(animation);
        attached = true;
    }
    // The dual texture effect with the UV transform was set up with the
    // material (model/material_builder.cpp).
    if (attached && game::RpMatFXMaterialGetEffects(target) != game::kMatFxDualUvTransform) {
        game::RpMatFXMaterialSetEffects(target, game::kMatFxUvTransform);
    }
    return attached;
}

}  // namespace model
