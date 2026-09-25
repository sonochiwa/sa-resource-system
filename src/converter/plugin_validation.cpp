#include "converter/plugin_validation.h"

#include "converter/ascii_text.h"
#include "converter/formats/breakable.h"
#include "converter/formats/gta_plugins.h"
#include "converter/formats/material_effects.h"
#include "converter/formats/uv_anim_dictionary.h"

#include <cmath>
#include <vector>

namespace {

// The game keeps node names in a 24-byte field and copies the chunk into it
// without a length check, so longer names overflow it.
constexpr size_t kGameNodeNameCapacity = 23;

// MatFX slot effect types with parameters.
constexpr uint32_t kSlotBumpMap = 1;
constexpr uint32_t kSlotEnvMap = 2;
constexpr uint32_t kSlotDual = 4;

bool IsMultipleOf(float value, float step) {
    const float scaled = value / step;
    return std::fabs(scaled - std::round(scaled)) < 1e-4f;
}

void CheckBreakableMesh(FormatStats& stats, const formats::Breakable& breakable) {
    constexpr ParserId id = ParserId::Breakable;
    stats.Tally(id, "position rule", std::to_string(breakable.positionRule));
    stats.Range(id, "vertices", static_cast<double>(breakable.positions.size()));
    stats.Range(id, "triangles", static_cast<double>(breakable.triangles.size()));
    stats.Range(id, "materials", static_cast<double>(breakable.materials.size()));
    NumberRange u;
    NumberRange v;
    NumberRange alpha;
    for (const formats::Vec2& texCoord : breakable.texCoords) {
        u.Add(texCoord.x);
        v.Add(texCoord.y);
    }
    for (const formats::Rgba& colour : breakable.colours) {
        alpha.Add(colour.a);
    }
    stats.Range(id, "texcoord u", u);
    stats.Range(id, "texcoord v", v);
    stats.Range(id, "vertex colour alpha", alpha);
    for (const formats::BreakableMaterial& material : breakable.materials) {
        stats.Tally(id, "texture", ToLowerAscii(material.texture));
        stats.Tally(id, "mask", material.mask.empty() ? "(none)" : ToLowerAscii(material.mask));
        stats.Range(id, "material colour r", material.colour.x);
        stats.Range(id, "material colour g", material.colour.y);
        stats.Range(id, "material colour b", material.colour.z);
    }
}

void CheckUvAnimation(FormatStats& stats, const formats::UvAnimation& animation) {
    constexpr ParserId id = ParserId::UvAnimDictionary;
    stats.Tally(id, "version", FormatHex(animation.version, 1));
    stats.Tally(id, "interpolator type", FormatHex(animation.typeId, 1));
    stats.Tally(id, "flags", FormatHex(animation.flags, 1));
    stats.Tally(id, "unused field", FormatHex(animation.unused, 1));
    stats.Tally(id, "name", animation.name);
    std::string channels;
    for (float channel : animation.nodeToUvChannel) {
        channels += (channels.empty() ? "" : ",") + FormatNumber(channel);
    }
    stats.Tally(id, "node to UV channel", channels);
    stats.Range(id, "key frames", static_cast<double>(animation.frames.size()));
    stats.Range(id, "duration", animation.duration);
    bool timesInRange = true;
    for (const formats::UvAnimKeyFrame& frame : animation.frames) {
        timesInRange = timesInRange && frame.time >= 0.0f && frame.time <= animation.duration;
        for (size_t i = 0; i < frame.uv.size(); ++i) {
            stats.Range(id, "parameter " + std::to_string(i), frame.uv[i]);
        }
    }
    stats.Tally(id, "key frame times within the duration", YesNo(timesInRange));
    size_t nodes = 0;
    while (nodes < animation.frames.size() && animation.frames[nodes].time == 0.0f) {
        ++nodes;
    }
    stats.Range(id, "opening key frames at time 0 (animated nodes)", static_cast<double>(nodes));
    bool interleaved = true;
    for (size_t i = nodes; i < animation.frames.size(); ++i) {
        const int32_t expected = static_cast<int32_t>(i - nodes);
        interleaved = interleaved && animation.frames[i].previous == expected;
    }
    stats.Tally(id, "each key frame follows the frame one node count earlier", YesNo(interleaved));
}

void CheckEffectSlot(FormatStats& stats, const formats::MaterialEffectSlot& slot) {
    constexpr ParserId id = ParserId::MaterialEffects;
    const std::string type = formats::MaterialEffectName(slot.type);
    stats.Tally(id, "slot effect", type);
    if (slot.type == kSlotBumpMap || slot.type == kSlotEnvMap) {
        stats.Range(id, type + " coefficient", slot.coefficient);
        stats.Tally(id, type + " first texture present", YesNo(slot.hasTexture[0]));
    }
    if (slot.type == kSlotBumpMap) {
        stats.Tally(id, type + " second texture present", YesNo(slot.hasTexture[1]));
    } else if (slot.type == kSlotEnvMap) {
        stats.Tally(id, type + " frame buffer alpha", std::to_string(slot.frameBufferAlpha));
        stats.Tally(id, type + " texture",
                    slot.hasTexture[0] ? ToLowerAscii(slot.textures[0]) : "(none)");
    } else if (slot.type == kSlotDual) {
        stats.Tally(id, type + " blend modes", std::to_string(slot.sourceBlend) + "/" +
                                                   std::to_string(slot.destinationBlend));
        stats.Tally(id, type + " texture present", YesNo(slot.hasTexture[0]));
    }
}
}

void CheckNodeName(FormatStats& stats, const std::string& file, formats::ByteSpan data) {
    constexpr ParserId id = ParserId::NodeName;
    stats.CountInput(id, file);
    formats::NodeName node;
    if (!stats.Record(id, file, formats::ParseNodeName(data, node))) {
        return;
    }
    stats.AddItems(id, 1);
    stats.Range(id, "length", static_cast<double>(node.name.size()));
    stats.Tally(id, "longer than the game's 23-character field",
                YesNo(node.name.size() > kGameNodeNameCapacity));
    stats.Tally(id, "contains NUL or non-printable bytes", YesNo(node.unusualBytes != 0));
}

void CheckNightVertexColours(FormatStats& stats, const std::string& file, formats::ByteSpan data,
                             uint32_t vertexCount) {
    constexpr ParserId id = ParserId::NightVertexColours;
    stats.CountInput(id, file);
    formats::NightVertexColours night;
    if (!stats.Record(id, file, formats::ParseNightVertexColours(data, vertexCount, night))) {
        return;
    }
    stats.AddItems(id, night.colours.size());
    stats.Tally(id, "colours present", YesNo(night.present));
    stats.Range(id, "vertices", vertexCount);
    NumberRange alpha;
    for (const formats::Rgba& colour : night.colours) {
        alpha.Add(colour.a);
    }
    stats.Range(id, "alpha", alpha);
}

void CheckBreakable(FormatStats& stats, const std::string& file, formats::ByteSpan data) {
    constexpr ParserId id = ParserId::Breakable;
    stats.CountInput(id, file);
    formats::Breakable breakable;
    if (!stats.Record(id, file, formats::ParseBreakable(data, breakable))) {
        return;
    }
    stats.Tally(id, "mesh present", YesNo(breakable.present));
    if (breakable.present) {
        stats.AddItems(id, 1);
        CheckBreakableMesh(stats, breakable);
    }
}

void CheckReflectionMaterial(FormatStats& stats, const std::string& file,
                             formats::ByteSpan data) {
    constexpr ParserId id = ParserId::ReflectionMaterial;
    stats.CountInput(id, file);
    formats::ReflectionMaterial reflection;
    if (!stats.Record(id, file, formats::ParseReflectionMaterial(data, reflection))) {
        return;
    }
    stats.AddItems(id, 1);
    stats.Range(id, "scale x", reflection.scaleX);
    stats.Range(id, "scale y", reflection.scaleY);
    stats.Range(id, "offset x", reflection.offsetX);
    stats.Range(id, "offset y", reflection.offsetY);
    stats.Range(id, "shininess", reflection.shininess);
    stats.Tally(id, "unused field", FormatHex(reflection.unused, 1));
    const bool eighths = IsMultipleOf(reflection.scaleX, 0.125f) &&
                         IsMultipleOf(reflection.scaleY, 0.125f) &&
                         IsMultipleOf(reflection.offsetX, 0.125f) &&
                         IsMultipleOf(reflection.offsetY, 0.125f);
    stats.Tally(id, "scale and offset are multiples of 1/8", YesNo(eighths));
    stats.Tally(id, "shininess is a multiple of 1/255",
                YesNo(IsMultipleOf(reflection.shininess, 1.0f / 255.0f)));
}

void CheckSpecularMaterial(FormatStats& stats, const std::string& file, formats::ByteSpan data) {
    constexpr ParserId id = ParserId::SpecularMaterial;
    stats.CountInput(id, file);
    formats::SpecularMaterial specular;
    if (!stats.Record(id, file, formats::ParseSpecularMaterial(data, specular))) {
        return;
    }
    stats.AddItems(id, 1);
    stats.Range(id, "level", specular.level);
    stats.Tally(id, "texture",
                specular.texture.empty() ? "(none)" : ToLowerAscii(specular.texture));
}

void CheckPipelineSet(FormatStats& stats, const std::string& file, formats::ByteSpan data) {
    constexpr ParserId id = ParserId::PipelineSet;
    stats.CountInput(id, file);
    uint32_t pipeline = 0;
    if (!stats.Record(id, file, formats::ParsePipelineSet(data, pipeline))) {
        return;
    }
    stats.AddItems(id, 1);
    stats.Tally(id, "pipeline ID", FormatHex(pipeline, 8));
}

void CheckUvAnimDictionary(FormatStats& stats, const std::string& file, formats::ByteSpan data) {
    constexpr ParserId id = ParserId::UvAnimDictionary;
    stats.CountInput(id, file);
    std::vector<formats::UvAnimation> animations;
    if (!stats.Record(id, file, formats::ParseUvAnimDictionary(data, animations))) {
        return;
    }
    stats.AddItems(id, animations.size());
    stats.Range(id, "animations per dictionary", static_cast<double>(animations.size()));
    for (const formats::UvAnimation& animation : animations) {
        CheckUvAnimation(stats, animation);
    }
}

void CheckMaterialEffects(FormatStats& stats, const std::string& file, formats::ByteSpan data) {
    constexpr ParserId id = ParserId::MaterialEffects;
    stats.CountInput(id, file);
    formats::MaterialEffects effects;
    if (!stats.Record(id, file, formats::ParseMaterialEffects(data, effects))) {
        return;
    }
    stats.AddItems(id, 1);
    stats.Tally(id, "material effect", formats::MaterialEffectName(effects.type));
    for (const formats::MaterialEffectSlot& slot : effects.slots) {
        CheckEffectSlot(stats, slot);
    }
}

void CheckAtomicMaterialEffects(FormatStats& stats, const std::string& file,
                                formats::ByteSpan data) {
    constexpr ParserId id = ParserId::MaterialEffects;
    stats.CountInput(id, file);
    bool enabled = false;
    if (stats.Record(id, file, formats::ParseAtomicMaterialEffects(data, enabled))) {
        stats.Tally(id, "atomic effects enabled", YesNo(enabled));
    }
}
