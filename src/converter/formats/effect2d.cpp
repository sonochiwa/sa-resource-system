#include "converter/formats/effect2d.h"

namespace formats {

namespace {

constexpr size_t kTextureNameSize = 24;
constexpr size_t kParticleNameSize = 24;
constexpr size_t kScriptNameSize = 8;
constexpr size_t kEntryExitNameSize = 8;
constexpr size_t kRoadsignLineSize = 16;

constexpr uint32_t kLightSizeWithDirection = 80;
constexpr uint32_t kLightSizeShort = 76;
constexpr uint32_t kEntryExitSizeWithTimes = 44;
constexpr uint32_t kEntryExitSizeShort = 40;

bool SizeAllowed(EffectType type, uint32_t size) {
    switch (type) {
    case EffectType::Light:
        return size == kLightSizeWithDirection || size == kLightSizeShort;
    case EffectType::Particle:
        return size == 24;
    case EffectType::PedAttractor:
        return size == 56;
    case EffectType::SunGlare:
        return size == 0;
    case EffectType::Interior:
        return size == 36;
    case EffectType::EntryExit:
        return size == kEntryExitSizeWithTimes || size == kEntryExitSizeShort;
    case EffectType::Roadsign:
        return size == 88;
    case EffectType::TriggerPoint:
        return size == 4;
    case EffectType::CoverPoint:
        return size == 12;
    case EffectType::Escalator:
        return size == 40;
    }
    return false;
}

LightEffect ReadLight(ByteReader& reader, uint32_t size) {
    LightEffect light;
    light.colour = reader.ReadRgba();
    light.coronaFarClip = reader.F32();
    light.pointLightRange = reader.F32();
    light.coronaSize = reader.F32();
    light.shadowSize = reader.F32();
    light.flashType = reader.U8();
    light.coronaReflection = reader.U8();
    light.flareType = reader.U8();
    light.shadowColourMultiplier = reader.U8();
    light.flags = reader.U8();
    light.coronaTexture = reader.FixedString(kTextureNameSize);
    light.shadowTexture = reader.FixedString(kTextureNameSize);
    light.shadowZDistance = reader.U8();
    light.flags = static_cast<uint16_t>(light.flags | reader.U8() << 8);
    light.hasDirection = size == kLightSizeWithDirection;
    if (light.hasDirection) {
        for (int8_t& component : light.direction) {
            component = reader.I8();
        }
    }
    // Both forms are the in-memory struct padded to a multiple of four bytes.
    reader.Skip(light.hasDirection ? 2 : 1);
    return light;
}

PedAttractorEffect ReadPedAttractor(ByteReader& reader) {
    PedAttractorEffect attractor;
    attractor.type = reader.I32();
    attractor.queueDirection = reader.ReadVec3();
    attractor.useDirection = reader.ReadVec3();
    attractor.forwardDirection = reader.ReadVec3();
    attractor.script = reader.FixedString(kScriptNameSize);
    attractor.probability = reader.I32();
    attractor.lookAt = reader.I16();
    attractor.flags = reader.I16();
    return attractor;
}

template <size_t N>
void ReadSigned(ByteReader& reader, std::array<int8_t, N>& values) {
    for (int8_t& value : values) {
        value = reader.I8();
    }
}

InteriorEffect ReadInterior(ByteReader& reader) {
    InteriorEffect interior;
    interior.type = reader.U8();
    interior.group = reader.I8();
    interior.width = reader.U8();
    interior.depth = reader.U8();
    interior.height = reader.U8();
    interior.door = reader.I8();
    ReadSigned(reader, interior.doorLimits);
    ReadSigned(reader, interior.windowLimits);
    ReadSigned(reader, interior.noGoLeft);
    ReadSigned(reader, interior.noGoBottom);
    ReadSigned(reader, interior.noGoWidth);
    ReadSigned(reader, interior.noGoDepth);
    interior.seed = reader.U8();
    interior.status = reader.U8();
    interior.rotation = reader.F32();
    return interior;
}

EntryExitEffect ReadEntryExit(ByteReader& reader, uint32_t size) {
    EntryExitEffect entry;
    entry.enterAngle = reader.F32();
    entry.radius = reader.ReadVec2();
    entry.exitPosition = reader.ReadVec3();
    entry.exitAngle = reader.F32();
    entry.interior = reader.I16();
    entry.flags = reader.U8();
    entry.skyColour = reader.U8();
    entry.name = reader.FixedString(kEntryExitNameSize);
    entry.hasTimes = size == kEntryExitSizeWithTimes;
    if (entry.hasTimes) {
        entry.timeOn = reader.U8();
        entry.timeOff = reader.U8();
        entry.flags = static_cast<uint16_t>(entry.flags | reader.U8() << 8);
        reader.Skip(1);
    }
    return entry;
}

RoadsignEffect ReadRoadsign(ByteReader& reader) {
    // Flags: bits 0-1 line count (0 means 4), bits 2-3 characters per line
    // (0 means 16, then 2, 4, 8), bits 4-5 palette.
    constexpr uint8_t kCharsPerLine[4] = {16, 2, 4, 8};
    RoadsignEffect sign;
    sign.size = reader.ReadVec2();
    sign.rotation = reader.ReadVec3();
    sign.flags = reader.U16();
    const uint8_t lines = sign.flags & 3;
    sign.lineCount = lines == 0 ? 4 : lines;
    sign.charsPerLine = kCharsPerLine[(sign.flags >> 2) & 3];
    sign.palette = (sign.flags >> 4) & 3;
    for (std::string& line : sign.lines) {
        line = reader.FixedString(kRoadsignLineSize);
    }
    reader.Skip(2);
    return sign;
}

CoverPointEffect ReadCoverPoint(ByteReader& reader) {
    CoverPointEffect cover;
    cover.direction = reader.ReadVec2();
    cover.usage = reader.U8();
    reader.Skip(3);
    return cover;
}

EscalatorEffect ReadEscalator(ByteReader& reader) {
    EscalatorEffect escalator;
    escalator.bottom = reader.ReadVec3();
    escalator.top = reader.ReadVec3();
    escalator.end = reader.ReadVec3();
    escalator.direction = reader.U8();
    reader.Skip(3);
    return escalator;
}

EffectData ReadPayload(ByteReader& reader, EffectType type, uint32_t size) {
    switch (type) {
    case EffectType::Light:
        return ReadLight(reader, size);
    case EffectType::Particle:
        return ParticleEffect{reader.FixedString(kParticleNameSize)};
    case EffectType::PedAttractor:
        return ReadPedAttractor(reader);
    case EffectType::SunGlare:
        return SunGlareEffect{};
    case EffectType::Interior:
        return ReadInterior(reader);
    case EffectType::EntryExit:
        return ReadEntryExit(reader, size);
    case EffectType::Roadsign:
        return ReadRoadsign(reader);
    case EffectType::TriggerPoint:
        return TriggerPointEffect{reader.I32()};
    case EffectType::CoverPoint:
        return ReadCoverPoint(reader);
    case EffectType::Escalator:
        return ReadEscalator(reader);
    }
    return SunGlareEffect{};
}

ParseStatus ReadEffect(ByteReader& reader, Effect2d& effect, size_t index) {
    const std::string where = "effect " + std::to_string(index);
    effect.position = reader.ReadVec3();
    effect.type = reader.U32();
    effect.payloadSize = reader.U32();
    const ByteSpan payload = reader.Take(effect.payloadSize);
    if (!reader.Ok()) {
        return reader.Status();
    }
    if (EffectTypeName(effect.type) == nullptr) {
        return InvalidStatus(where + " has unknown type " + std::to_string(effect.type));
    }
    const EffectType type = static_cast<EffectType>(effect.type);
    if (!SizeAllowed(type, effect.payloadSize)) {
        return InvalidStatus(where + ": " + EffectTypeName(effect.type) + " payload of " +
                             std::to_string(effect.payloadSize) + " bytes");
    }
    ByteReader payloadReader(payload);
    effect.data = ReadPayload(payloadReader, type, effect.payloadSize);
    ParseStatus status = payloadReader.Finish(EffectTypeName(effect.type));
    if (!status.Ok()) {
        status.message = where + ": " + status.message;
    }
    return status;
}

}

ParseStatus ParseEffects2d(ByteSpan data, std::vector<Effect2d>& effects) {
    // The smallest entry is a sun glare: position, type and size only.
    constexpr size_t kEntryHeaderSize = 20;
    ByteReader reader(data);
    const uint32_t count = reader.U32();
    if (!reader.HasItems(count, kEntryHeaderSize)) {
        return reader.Status();
    }
    effects.resize(count);
    for (size_t i = 0; i < effects.size(); ++i) {
        const ParseStatus status = ReadEffect(reader, effects[i], i);
        if (!status.Ok()) {
            return status;
        }
    }
    return reader.Finish("the last effect");
}

const char* EffectTypeName(uint32_t type) {
    switch (static_cast<EffectType>(type)) {
    case EffectType::Light:
        return "light";
    case EffectType::Particle:
        return "particle";
    case EffectType::PedAttractor:
        return "ped attractor";
    case EffectType::SunGlare:
        return "sun glare";
    case EffectType::Interior:
        return "interior";
    case EffectType::EntryExit:
        return "entry/exit";
    case EffectType::Roadsign:
        return "roadsign";
    case EffectType::TriggerPoint:
        return "trigger point";
    case EffectType::CoverPoint:
        return "cover point";
    case EffectType::Escalator:
        return "escalator";
    }
    return nullptr;
}

}
