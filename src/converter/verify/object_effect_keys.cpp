#include "converter/verify/object_effect_keys.h"

#include "converter/verify/object_state.h"

#include <cstdio>
#include <variant>

namespace verify {

namespace {

std::string N(float value) {
    return ExactNumber(value);
}

std::string Vec(const formats::Vec3& v) {
    return "(" + N(v.x) + " " + N(v.y) + " " + N(v.z) + ")";
}

std::string Vec(const formats::Vec2& v) {
    return "(" + N(v.x) + " " + N(v.y) + ")";
}

std::string Line(const formats::LightEffect& light, const std::string& position) {
    std::string key = "light " + position;
    key += " rgba=" + std::to_string(light.colour.r) + "," + std::to_string(light.colour.g) + "," +
           std::to_string(light.colour.b) + "," + std::to_string(light.colour.a);
    key += " far=" + N(light.coronaFarClip) + " range=" + N(light.pointLightRange) +
           " size=" + N(light.coronaSize) + " shadow=" + N(light.shadowSize);
    key += " flash=" + std::to_string(light.flashType) +
           " refl=" + std::to_string(light.coronaReflection) +
           " flare=" + std::to_string(light.flareType) +
           " mult=" + std::to_string(light.shadowColourMultiplier) +
           " flags=" + std::to_string(light.flags);
    key += " corona=" + light.coronaTexture + " shadowtex=" + light.shadowTexture +
           " z=" + std::to_string(light.shadowZDistance);
    if (!light.hasDirection) {
        return key + " dir=none";
    }
    return key + " dir=" + std::to_string(light.direction[0]) + "," +
           std::to_string(light.direction[1]) + "," + std::to_string(light.direction[2]);
}

std::string InteriorLine(const formats::InteriorEffect& e, const std::string& position) {
    std::string key = "interior " + position + " type=" + std::to_string(e.type) +
                      " group=" + std::to_string(e.group) + " size=" + std::to_string(e.width) +
                      "," + std::to_string(e.depth) + "," + std::to_string(e.height) +
                      " door=" + std::to_string(e.door) + " limits";
    for (int8_t value : e.doorLimits) {
        key += " " + std::to_string(value);
    }
    for (int8_t value : e.windowLimits) {
        key += " " + std::to_string(value);
    }
    key += " nogo";
    for (const auto* values : {&e.noGoLeft, &e.noGoBottom, &e.noGoWidth, &e.noGoDepth}) {
        for (int8_t value : *values) {
            key += " " + std::to_string(value);
        }
    }
    return key + " seed=" + std::to_string(e.seed) + " status=" + std::to_string(e.status) +
           " rot=" + N(e.rotation);
}

std::string EntryExitLine(const formats::EntryExitEffect& e, const std::string& position) {
    const std::string times =
        e.hasTimes ? std::to_string(e.timeOn) + "," + std::to_string(e.timeOff) : "none";
    return "enex " + position + " enter=" + N(e.enterAngle) + " radius=" + Vec(e.radius) +
           " exit=" + Vec(e.exitPosition) + " exitAngle=" + N(e.exitAngle) +
           " interior=" + std::to_string(e.interior) + " flags=" + std::to_string(e.flags) +
           " sky=" + std::to_string(e.skyColour) + " name=" + e.name + " times=" + times;
}

}

std::string ExactNumber(float value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.9g", static_cast<double>(value));
    return text;
}

std::string EffectKey(const formats::Effect2d& effect) {
    const std::string position = Vec(effect.position);
    if (const auto* light = std::get_if<formats::LightEffect>(&effect.data)) {
        return Line(*light, position);
    }
    if (const auto* particle = std::get_if<formats::ParticleEffect>(&effect.data)) {
        return "particle " + position + " fx=" + particle->name;
    }
    if (const auto* a = std::get_if<formats::PedAttractorEffect>(&effect.data)) {
        return "attractor " + position + " type=" + std::to_string(a->type) +
               " q=" + Vec(a->queueDirection) + " u=" + Vec(a->useDirection) +
               " f=" + Vec(a->forwardDirection) + " script=" + a->script +
               " prob=" + std::to_string(a->probability) + " unk1=" + std::to_string(a->lookAt) +
               " flags=" + std::to_string(a->flags);
    }
    if (std::holds_alternative<formats::SunGlareEffect>(effect.data)) {
        return "sunGlare " + position;
    }
    if (const auto* interior = std::get_if<formats::InteriorEffect>(&effect.data)) {
        return InteriorLine(*interior, position);
    }
    if (const auto* e = std::get_if<formats::EntryExitEffect>(&effect.data)) {
        return EntryExitLine(*e, position);
    }
    if (const auto* sign = std::get_if<formats::RoadsignEffect>(&effect.data)) {
        std::string key = "roadsign " + position + " size=" + Vec(sign->size) +
                          " rot=" + Vec(sign->rotation) + " flags=" + std::to_string(sign->flags);
        for (const std::string& line : sign->lines) {
            key += " [" + line + "]";
        }
        return key;
    }
    if (const auto* trigger = std::get_if<formats::TriggerPointEffect>(&effect.data)) {
        return "triggerPoint " + position + " id=" + std::to_string(trigger->id);
    }
    if (const auto* cover = std::get_if<formats::CoverPointEffect>(&effect.data)) {
        return "cover " + position + " dir=" + Vec(cover->direction) +
               " usage=" + std::to_string(cover->usage);
    }
    if (const auto* escalator = std::get_if<formats::EscalatorEffect>(&effect.data)) {
        return "escalator " + position + " bottom=" + Vec(escalator->bottom) +
               " top=" + Vec(escalator->top) + " end=" + Vec(escalator->end) +
               " dir=" + std::to_string(escalator->direction);
    }
    return "type " + std::to_string(effect.type) + " " + position;
}

}
