#include "autotest/object_dump.h"

#include "autotest/clump_dump.h"
#include "autotest/collision_dump.h"
#include "autotest/dump_text.h"
#include "autotest/txd_dump.h"
#include "core/log.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/object_api.h"
#include "game/rw_api.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace autotest {
namespace {

// C2dEffect: CVector position, uint8 type at 0x0C, the type's fields from 0x10.
constexpr size_t k2dEffectType = 0x0C;
constexpr size_t kFields = 0x10;
// BreakInfo_t: position rule, then counts each followed by their arrays.
constexpr size_t kBreakVertices = 0x04;
constexpr size_t kBreakPositions = 0x08;
constexpr size_t kBreakTexCoords = 0x0C;
constexpr size_t kBreakColours = 0x10;
constexpr size_t kBreakTriangles = 0x14;
constexpr size_t kBreakTriangleData = 0x18;
constexpr size_t kBreakTriangleMaterials = 0x1C;
constexpr size_t kBreakMaterials = 0x20;
constexpr size_t kBreakTextures = 0x24;
constexpr size_t kBreakColourFloats = 0x30;
constexpr size_t kRoadsignLineSize = 16;
constexpr size_t kRoadsignLines = 4;

template <typename T>
T Read(const uint8_t* base, size_t offset) {
    T value{};
    std::memcpy(&value, base + offset, sizeof(T));
    return value;
}

int32_t Global(uintptr_t address) {
    return *reinterpret_cast<const int32_t*>(address);
}

// Floats as stored: nine digits read back as the same value.
std::string Exact(float value) {
    return Format("%.9g", static_cast<double>(value));
}

std::string Floats(const uint8_t* effect, size_t offset, size_t count) {
    std::string text = "(";
    for (size_t i = 0; i < count; ++i) {
        text += (i ? " " : "") + Exact(Read<float>(effect, offset + i * sizeof(float)));
    }
    return text + ")";
}

std::string Bytes(const uint8_t* effect, size_t offset, size_t count, bool isSigned) {
    std::string text;
    for (size_t i = 0; i < count; ++i) {
        const int value = isSigned ? static_cast<int8_t>(effect[offset + i]) : effect[offset + i];
        text += (i ? "," : "") + std::to_string(value);
    }
    return text;
}

std::string Text(const uint8_t* effect, size_t offset, size_t size) {
    return std::string(reinterpret_cast<const char*>(effect + offset),
                       strnlen(reinterpret_cast<const char*>(effect + offset), size));
}

std::string TextureName(const uint8_t* effect, size_t offset) {
    const auto* texture = Read<const game::RwTexture*>(effect, offset);
    return texture ? texture->name : "-";
}

std::string RoadsignText(const uint8_t* effect) {
    const auto* text = Read<const char*>(effect, kFields + 0x18);
    std::string lines;
    for (size_t i = 0; text && i < kRoadsignLines; ++i) {
        lines += "[" + std::string(text + i * kRoadsignLineSize, kRoadsignLineSize) + "]";
    }
    return lines + (Read<const void*>(effect, kFields + 0x1C) ? " atomic" : " no atomic");
}

std::string EffectFields(const uint8_t* e, uint8_t type) {
    switch (type) {
    case 0:
        return "rgba=" + Bytes(e, 0x10, 4, false) + " dist=" + Floats(e, 0x14, 4) +
               Format(" flags=0x%04X", Read<uint16_t>(e, 0x24)) +
               " bytes=" + Bytes(e, 0x26, 5, false) +
               " dir=" + Bytes(e, 0x2B, 3, true) + " corona=" + TextureName(e, 0x30) +
               " shadowtex=" + TextureName(e, 0x34);
    case 1:
        return "fx=" + Text(e, 0x10, 24);
    case 3:
        return "q=" + Floats(e, 0x10, 3) + " u=" + Floats(e, 0x1C, 3) + " f=" + Floats(e, 0x28, 3) +
               " type,prob,unk,flags=" + Bytes(e, 0x34, 4, false) + " script=" + Text(e, 0x38, 8);
    case 5:
        return "bytes=" + Bytes(e, 0x10, 30, true) + " seed,status=" + Bytes(e, 0x2E, 2, false) +
               " rot=" + Exact(Read<float>(e, 0x30));
    case 6:
        return "enter=" + Exact(Read<float>(e, 0x10)) + " radius=" + Floats(e, 0x14, 2) +
               " exit=" + Floats(e, 0x1C, 3) + " exitAngle=" + Exact(Read<float>(e, 0x28)) +
               Format(" interior=%d", Read<int16_t>(e, 0x2C)) + " flags1,sky=" +
               Bytes(e, 0x2E, 2, false) + " name=" + Text(e, 0x30, 8) + " on,off,flags2=" +
               Bytes(e, 0x38, 3, false);
    case 7:
        return "size=" + Floats(e, 0x10, 2) + " rot=" + Floats(e, 0x18, 3) +
               Format(" flags=0x%04X ", Read<uint16_t>(e, 0x24)) + RoadsignText(e);
    case 8:
        return Format("id=%d", Read<int32_t>(e, 0x10));
    case 9:
        return "dir=" + Floats(e, 0x10, 2) + Format(" usage=%u", e[0x18]);
    case 10:
        return "bottom=" + Floats(e, 0x10, 3) + " top=" + Floats(e, 0x1C, 3) +
               " end=" + Floats(e, 0x28, 3) + Format(" dir=%u", e[0x34]);
    default:
        return std::string();
    }
}

Lines EffectLines(void* modelInfo) {
    const uint8_t count = game::Model2dfxCount(modelInfo);
    Lines lines = {Format("2dfx count=%u", count)};
    for (uint8_t i = 0; i < count; ++i) {
        const uint8_t* effect = game::Model2dEffect(modelInfo, i);
        if (!effect) {
            lines.push_back("2dfx missing");
            continue;
        }
        const uint8_t type = effect[k2dEffectType];
        lines.push_back(Format("2dfx type=%u pos=", type) + Floats(effect, 0, 3) + " " +
                        EffectFields(effect, type));
    }
    return lines;
}

// Night colours averaged over the triangle corners, so vertex order and
// welding do not show.
std::string NightLine(const game::RpGeometry* geometry) {
    const auto* base = reinterpret_cast<const uint8_t*>(geometry);
    const auto offset = static_cast<size_t>(Global(game::kNightColourPluginOffset));
    const auto* night = Read<const game::RwRGBA*>(base, offset);
    if (!night) {
        return "night none";
    }
    double sums[4] = {};
    size_t corners = 0;
    for (int32_t t = 0; t < geometry->numTriangles; ++t) {
        for (const uint16_t corner : geometry->triangles[t].vertIndex) {
            const game::RwRGBA& c = night[corner];
            sums[0] += c.red;
            sums[1] += c.green;
            sums[2] += c.blue;
            sums[3] += c.alpha;
            ++corners;
        }
    }
    std::string line = "night col=(";
    for (int i = 0; i < 4; ++i) {
        line += (i ? " " : "") + Precise(corners ? sums[i] / static_cast<double>(corners) : 0.0);
    }
    return line + ")";
}

Lines BreakableLines(const game::RpGeometry* geometry) {
    const auto* base = reinterpret_cast<const uint8_t*>(geometry);
    const auto* info = Read<const uint8_t*>(base, static_cast<size_t>(
                                                      Global(game::kBreakablePluginOffset)));
    if (!info) {
        return {"breakable none"};
    }
    const uint16_t vertices = Read<uint16_t>(info, kBreakVertices);
    const uint16_t triangles = Read<uint16_t>(info, kBreakTriangles);
    const uint16_t materials = Read<uint16_t>(info, kBreakMaterials);
    const auto* positions = Read<const game::RwV3d*>(info, kBreakPositions);
    const auto* uvs = Read<const game::RwTexCoords*>(info, kBreakTexCoords);
    const auto* colours = Read<const game::RwRGBA*>(info, kBreakColours);
    const auto* corners = Read<const uint16_t*>(info, kBreakTriangleData);
    const auto* triangleMaterials = Read<const uint16_t*>(info, kBreakTriangleMaterials);
    double sums[9] = {};
    for (size_t t = 0; t < triangles; ++t) {
        for (size_t c = 0; c < 3; ++c) {
            const uint16_t v = corners[t * 3 + c];
            const double values[9] = {positions[v].x,
                                      positions[v].y,
                                      positions[v].z,
                                      uvs[v].u,
                                      uvs[v].v,
                                      static_cast<double>(colours[v].red),
                                      static_cast<double>(colours[v].green),
                                      static_cast<double>(colours[v].blue),
                                      static_cast<double>(colours[v].alpha)};
            for (size_t i = 0; i < 9; ++i) {
                sums[i] += values[i];
            }
        }
    }
    std::string averages;
    for (size_t i = 0; i < 9; ++i) {
        averages += (i ? " " : "") + Precise(triangles ? sums[i] / (3.0 * triangles) : 0.0);
    }
    Lines lines = {Format("breakable rule=%u verts=%u tris=%u materials=%u corners=(",
                          Read<uint32_t>(info, 0), vertices, triangles, materials) +
                   averages + ")"};
    const auto* textures = Read<game::RwTexture* const*>(info, kBreakTextures);
    const auto* floats = Read<const float*>(info, kBreakColourFloats);
    Lines fragments;
    for (size_t m = 0; m < materials; ++m) {
        size_t used = 0;
        for (size_t t = 0; t < triangles; ++t) {
            used += triangleMaterials[t] == m ? 1 : 0;
        }
        const char* texture = textures[m] ? textures[m]->name : "-";
        fragments.push_back(Format("  fragment tex=%s col=", texture) + Exact(floats[m * 3]) + "," +
                            Exact(floats[m * 3 + 1]) + "," + Exact(floats[m * 3 + 2]) +
                            Format(" tris=%u", static_cast<unsigned>(used)));
    }
    std::sort(fragments.begin(), fragments.end());
    lines.insert(lines.end(), fragments.begin(), fragments.end());
    return lines;
}

// What the atomic block of clump_dump does not show.
Lines AtomicExtras(game::RpAtomic* atomic) {
    Lines lines;
    const game::RpGeometry* geometry = atomic->geometry;
    lines.push_back(Format("  pipeline id=0x%08X", game::AtomicPipelineId(atomic)));
    if (!geometry) {
        return lines;
    }
    lines.push_back("  " + NightLine(geometry));
    Indent(lines, BreakableLines(geometry), "  ");
    Lines animated;
    for (int32_t i = 0; i < geometry->matList.numMaterials; ++i) {
        const game::RpMaterial* material = geometry->matList.materials[i];
        if (game::MaterialHasUvAnimation(material)) {
            animated.push_back(Format("  uvanim material tex=%s",
                                      material->texture ? material->texture->name : "-"));
        }
    }
    lines.insert(lines.end(), animated.begin(), animated.end());
    return lines;
}

Lines AtomicSection(const char* label, game::RpAtomic* atomic) {
    Lines lines = {label};
    if (!atomic) {
        lines.push_back("  none");
        return lines;
    }
    Indent(lines, DetachedAtomicBlock(atomic), "  ");
    Indent(lines, AtomicExtras(atomic), "");
    return lines;
}

// Per atomic of a clump, sorted by frame name so creation order does not show.
Lines ClumpAtomicLines(game::RpClump* clump) {
    std::vector<Lines> sections;
    const game::RwLLLink* end = &clump->atomicList.link;
    for (game::RwLLLink* link = end->next; link != end; link = link->next) {
        auto* atomic = reinterpret_cast<game::RpAtomic*>(
            reinterpret_cast<uint8_t*>(link) - offsetof(game::RpAtomic, inClumpLink));
        const auto* frame = static_cast<const game::RwFrame*>(atomic->object.parent);
        Lines section = {std::string("atomic extras ") + (frame ? game::FrameName(frame) : "-")};
        Indent(section, AtomicExtras(atomic), "");
        sections.push_back(section);
    }
    std::sort(sections.begin(), sections.end());
    Lines lines;
    for (const Lines& section : sections) {
        lines.insert(lines.end(), section.begin(), section.end());
    }
    return lines;
}

}  // namespace

void DumpObjectModel(int32_t modelId, const char* source) {
    void* modelInfo = game::ModelInfo(modelId);
    auto* object = modelInfo ? game::ModelClump(modelInfo) : nullptr;
    core::Log("--- dump begin: model %d ---", modelId);
    if (!object) {
        core::Log("model %d is not loaded", modelId);
        core::Log("--- dump end ---");
        return;
    }
    core::Log("source %s", source);
    const uint8_t type = game::ModelType(modelInfo);
    core::Log("model type=%u txd=%d", type, game::ModelTxdIndex(modelInfo));
    if (type == game::kModelInfoTypeClump || type == game::kModelInfoTypeWeapon) {
        Emit(FrameBlock(static_cast<game::RwFrame*>(object->object.parent)));
        Emit(ClumpAtomicLines(object));
    } else {
        auto* atomic = reinterpret_cast<game::RpAtomic*>(object);
        Emit(AtomicSection("atomic", atomic));
        if (game::IsDamageAtomicModel(modelInfo)) {
            const auto* base = static_cast<const uint8_t*>(modelInfo);
            Emit(AtomicSection("damaged atomic",
                               Read<game::RpAtomic*>(base, game::kModelInfoDamagedAtomic)));
        }
    }
    Emit(EffectLines(modelInfo));
    Emit(CollisionBlock(game::ModelColModel(modelInfo)));
    Emit(DictionaryBlock("txd", game::ModelTxdIndex(modelInfo)));
    core::Log("--- dump end ---");
}

}  // namespace autotest
