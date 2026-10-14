#include "model/uv_animations.h"
#include "model/uv_animation_stream.h"

#include "core/json.h"
#include "core/log.h"
#include "game/object_api.h"
#include "game/plugin_types.h"
#include "game/rw_api.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace model {
UvAnimationSlots UvAnimationStreams(const cgltf_material* material) {
    const char* json = material ? material->extras.data : nullptr;
    core::JsonValue root;
    std::string error;
    if (!json || !core::ParseJson(json, std::strlen(json), root, error)) {
        return {};
    }
    const core::JsonValue* gtasa = root.Find("gtasa");
    const core::JsonValue* animations = gtasa ? gtasa->Find("uvAnimations") : nullptr;
    UvAnimationSlots slots;
    for (size_t i = 0; animations && i < animations->Items().size(); ++i) {
        const core::JsonValue& animation = animations->Items()[i];
        const size_t slot = static_cast<size_t>(animation.NumberOr("slot", static_cast<double>(i)));
        if (slot >= kUvAnimationSlots) {
            core::Log("UV animation %s: slot %u is past the eight the plugin has",
                      animation.StringOr("name", "").c_str(), static_cast<unsigned>(slot));
            continue;
        }
        slots.resize(std::max(slots.size(), slot + 1));
        // The UV Animation PLG holds one animation per slot.
        UvAnimationSlot& target = slots[slot];
        if (!target.stream.empty() || !target.placeholder.empty()) {
            core::Log("UV animation %s: slot %u already plays another animation; dropped",
                      animation.StringOr("name", "").c_str(), static_cast<unsigned>(slot));
            continue;
        }
        if (animation.Find("keys")) {
            target.stream = UvAnimationStream(animation);
        } else {
            target.placeholder = animation.StringOr("name", "");
        }
    }
    return slots;
}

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
