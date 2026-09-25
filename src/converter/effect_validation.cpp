#include "converter/effect_validation.h"

#include "converter/ascii_text.h"
#include "converter/formats/effect2d.h"

#include <cmath>
#include <vector>

namespace {

constexpr ParserId kId = ParserId::Effect2d;

class EffectRecorder {
public:
    EffectRecorder(FormatStats& output, const char* type) : stats(output), prefix(type) {}

    void Range(const char* field, double value) {
        stats.Range(kId, prefix + "." + field, value);
    }
    void Tally(const char* field, const std::string& value) {
        stats.Tally(kId, prefix + "." + field, value);
    }
    void Bits(const char* field, uint32_t flags, int count) {
        for (int bit = 0; bit < count; ++bit) {
            if ((flags >> bit & 1) != 0) {
                Tally(field, "bit " + std::to_string(bit));
            }
        }
    }
    void Length(const char* field, const formats::Vec3& v) {
        Range(field, std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
    }

private:
    FormatStats& stats;
    std::string prefix;
};

void CheckLight(FormatStats& stats, const formats::LightEffect& light) {
    EffectRecorder record(stats, "light");
    record.Range("colour r", light.colour.r);
    record.Range("colour g", light.colour.g);
    record.Range("colour b", light.colour.b);
    record.Range("colour a", light.colour.a);
    record.Range("corona far clip", light.coronaFarClip);
    record.Range("point light range", light.pointLightRange);
    record.Range("corona size", light.coronaSize);
    record.Range("shadow size", light.shadowSize);
    record.Range("shadow colour multiplier", light.shadowColourMultiplier);
    record.Range("shadow z distance", light.shadowZDistance);
    record.Tally("flash type", std::to_string(light.flashType));
    record.Tally("corona reflection", std::to_string(light.coronaReflection));
    record.Tally("flare type", std::to_string(light.flareType));
    record.Bits("flags", light.flags, 16);
    record.Tally("corona texture", ToLowerAscii(light.coronaTexture));
    record.Tally("shadow texture",
                 light.shadowTexture.empty() ? "(none)" : ToLowerAscii(light.shadowTexture));
    record.Tally("has direction", YesNo(light.hasDirection));
    if (light.hasDirection) {
        record.Range("direction x", light.direction[0]);
        record.Range("direction y", light.direction[1]);
        record.Range("direction z", light.direction[2]);
    }
}

void CheckPedAttractor(FormatStats& stats, const formats::PedAttractorEffect& attractor) {
    EffectRecorder record(stats, "ped attractor");
    record.Tally("type", std::to_string(attractor.type));
    record.Tally("script", attractor.script.empty() ? "(none)" : attractor.script);
    record.Range("probability", attractor.probability);
    record.Range("look at", attractor.lookAt);
    record.Range("flags", attractor.flags);
    record.Length("queue direction length", attractor.queueDirection);
    record.Length("use direction length", attractor.useDirection);
    record.Length("forward direction length", attractor.forwardDirection);
}

template <size_t N>
void RangeAll(EffectRecorder& record, const char* field, const std::array<int8_t, N>& values) {
    for (int8_t value : values) {
        record.Range(field, value);
    }
}

void CheckInterior(FormatStats& stats, const formats::InteriorEffect& interior) {
    EffectRecorder record(stats, "interior");
    record.Tally("type", std::to_string(interior.type));
    record.Range("group", interior.group);
    record.Range("width", interior.width);
    record.Range("depth", interior.depth);
    record.Range("height", interior.height);
    record.Range("door", interior.door);
    RangeAll(record, "door limits", interior.doorLimits);
    RangeAll(record, "window limits", interior.windowLimits);
    RangeAll(record, "no-go left", interior.noGoLeft);
    RangeAll(record, "no-go bottom", interior.noGoBottom);
    RangeAll(record, "no-go width", interior.noGoWidth);
    RangeAll(record, "no-go depth", interior.noGoDepth);
    record.Range("seed", interior.seed);
    record.Range("status", interior.status);
    record.Range("rotation", interior.rotation);
}

void CheckEntryExit(FormatStats& stats, const formats::EntryExitEffect& entry) {
    EffectRecorder record(stats, "entry/exit");
    record.Range("enter angle", entry.enterAngle);
    record.Range("radius x", entry.radius.x);
    record.Range("radius y", entry.radius.y);
    record.Range("exit x", entry.exitPosition.x);
    record.Range("exit y", entry.exitPosition.y);
    record.Range("exit z", entry.exitPosition.z);
    record.Range("exit angle", entry.exitAngle);
    record.Range("interior", entry.interior);
    record.Range("sky colour", entry.skyColour);
    record.Bits("flags", entry.flags, 16);
    record.Tally("has times", YesNo(entry.hasTimes));
    if (entry.hasTimes) {
        record.Range("time on", entry.timeOn);
        record.Range("time off", entry.timeOff);
        record.Tally("time off differs from time on", YesNo(entry.timeOff != entry.timeOn));
    }
    record.Tally("name", entry.name.empty() ? "(none)" : entry.name);
}

void CheckRoadsign(FormatStats& stats, const formats::RoadsignEffect& sign) {
    EffectRecorder record(stats, "roadsign");
    record.Range("size x", sign.size.x);
    record.Range("size y", sign.size.y);
    record.Range("rotation x", sign.rotation.x);
    record.Range("rotation y", sign.rotation.y);
    record.Range("rotation z", sign.rotation.z);
    record.Tally("lines", std::to_string(sign.lineCount));
    record.Tally("characters per line", std::to_string(sign.charsPerLine));
    record.Tally("palette", std::to_string(sign.palette));
    record.Tally("flag bits above 5 set", YesNo((sign.flags >> 6) != 0));
    for (const std::string& line : sign.lines) {
        record.Range("text length", static_cast<double>(line.size()));
    }
}

void CheckEscalator(FormatStats& stats, const formats::EscalatorEffect& escalator) {
    EffectRecorder record(stats, "escalator");
    record.Tally("direction", std::to_string(escalator.direction));
    record.Range("rise", escalator.top.z - escalator.bottom.z);
    const bool endMatches =
        escalator.end.z == (escalator.direction != 0 ? escalator.top.z : escalator.bottom.z);
    record.Tally("end height matches the direction", YesNo(endMatches));
}

void CheckEffect(FormatStats& stats, const formats::Effect2d& effect) {
    const char* type = formats::EffectTypeName(effect.type);
    stats.Tally(kId, "type", std::to_string(effect.type) + " " + type);
    stats.Tally(kId, "payload size", std::string(type) + " " + std::to_string(effect.payloadSize));
    if (const auto* light = std::get_if<formats::LightEffect>(&effect.data)) {
        CheckLight(stats, *light);
    } else if (const auto* particle = std::get_if<formats::ParticleEffect>(&effect.data)) {
        EffectRecorder(stats, "particle").Tally("name", ToLowerAscii(particle->name));
    } else if (const auto* attractor = std::get_if<formats::PedAttractorEffect>(&effect.data)) {
        CheckPedAttractor(stats, *attractor);
    } else if (const auto* interior = std::get_if<formats::InteriorEffect>(&effect.data)) {
        CheckInterior(stats, *interior);
    } else if (const auto* entry = std::get_if<formats::EntryExitEffect>(&effect.data)) {
        CheckEntryExit(stats, *entry);
    } else if (const auto* sign = std::get_if<formats::RoadsignEffect>(&effect.data)) {
        CheckRoadsign(stats, *sign);
    } else if (const auto* trigger = std::get_if<formats::TriggerPointEffect>(&effect.data)) {
        EffectRecorder(stats, "trigger point").Tally("id", std::to_string(trigger->id));
    } else if (const auto* cover = std::get_if<formats::CoverPointEffect>(&effect.data)) {
        EffectRecorder record(stats, "cover point");
        record.Range("direction x", cover->direction.x);
        record.Range("direction y", cover->direction.y);
        record.Tally("usage", std::to_string(cover->usage));
    } else if (const auto* escalator = std::get_if<formats::EscalatorEffect>(&effect.data)) {
        CheckEscalator(stats, *escalator);
    }
}

}

void CheckEffects2d(FormatStats& stats, const std::string& file, formats::ByteSpan data) {
    stats.CountInput(kId, file);
    std::vector<formats::Effect2d> effects;
    if (!stats.Record(kId, file, formats::ParseEffects2d(data, effects))) {
        return;
    }
    stats.AddItems(kId, effects.size());
    stats.Range(kId, "effects per geometry", static_cast<double>(effects.size()));
    for (const formats::Effect2d& effect : effects) {
        CheckEffect(stats, effect);
    }
}
