#include "selftest/clump_dump.h"

#include "core/log.h"
#include "game/addresses.h"
#include "game/game_api.h"
#include "game/rw_api.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace selftest {
namespace {

using Lines = std::vector<std::string>;

// rpATOMIC, the object type of atomics in a frame's object list.
constexpr uint8_t kObjectTypeAtomic = 1;

std::string Format(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    return buffer;
}

// Three decimals, with -0.000 printed as 0.000 so signs of zero never differ.
std::string Number(float value) {
    const double rounded = std::round(static_cast<double>(value) * 1000.0) / 1000.0;
    return Format("%.3f", rounded == 0.0 ? 0.0 : rounded);
}

std::string Vector(const game::RwV3d& v) {
    return "(" + Number(v.x) + " " + Number(v.y) + " " + Number(v.z) + ")";
}

void Indent(Lines& lines, const Lines& block, const std::string& prefix) {
    for (const std::string& line : block) {
        lines.push_back(prefix + line);
    }
}

std::string MaterialLine(const game::RpMaterial* material) {
    const game::RwRGBA& c = material->color;
    std::string line = Format("material rgba=%u,%u,%u,%u tex=%s surface=", c.red, c.green,
                              c.blue, c.alpha, material->texture ? material->texture->name : "-");
    line += Number(material->surfaceProps.ambient) + "," + Number(material->surfaceProps.diffuse);
    if (game::RpMatFXMaterialGetEffects(material) == game::kMatFxEnvMap) {
        const game::RwTexture* env = game::RpMatFXMaterialGetEnvMapTexture(material);
        line += Format(" env=%s coef=", env ? env->name : "-") +
                Number(game::RpMatFXMaterialGetEnvMapCoefficient(material));
    }
    game::ReflectionData reflection = {};
    if (game::MaterialReflection(material, reflection)) {
        line += Format(" refl=%d,%d,%d,%d,%u", reflection.scaleX, reflection.scaleY,
                       reflection.transScaleX, reflection.transScaleY, reflection.shininess);
    }
    float specularity = 0.0f;
    const game::RwTexture* specular = nullptr;
    if (game::MaterialSpecular(material, specularity, specular)) {
        line += " spec=" + Number(specularity) + Format(" %s", specular ? specular->name : "-");
    }
    return line;
}

Lines AtomicBlock(const game::RpAtomic* atomic) {
    Lines lines;
    const game::RpGeometry* geometry = atomic->geometry;
    lines.push_back(Format("atomic flags=0x%02X vis=0x%04X render=0x%08X", atomic->object.flags,
                           game::AtomicVisibilityFlags(atomic),
                           reinterpret_cast<uintptr_t>(atomic->renderCallBack)));
    if (!geometry) {
        return lines;
    }
    const game::RwSphere& sphere = geometry->morphTarget[0].boundingSphere;
    lines.push_back(Format("  geometry flags=0x%08X verts=%d tris=%d uvsets=%d materials=%d",
                           geometry->flags, geometry->numVertices, geometry->numTriangles,
                           geometry->numTexCoordSets, geometry->matList.numMaterials) +
                    " sphere=" + Vector(sphere.center) + " r=" + Number(sphere.radius));
    Lines materials;
    for (int32_t i = 0; i < geometry->matList.numMaterials; ++i) {
        materials.push_back("  " + MaterialLine(geometry->matList.materials[i]));
    }
    std::sort(materials.begin(), materials.end());
    lines.insert(lines.end(), materials.begin(), materials.end());
    return lines;
}

Lines FrameBlock(game::RwFrame* frame) {
    const game::RwMatrix& m = frame->modelling;
    Lines lines = {Format("frame %s id=%d", game::FrameName(frame), game::FrameHierarchyId(frame)) +
                   " pos=" + Vector(m.pos) + " right=" + Vector(m.right) + " up=" + Vector(m.up) +
                   " at=" + Vector(m.at)};

    std::vector<Lines> children;
    const game::RwLLLink* end = &frame->objectList.link;
    for (const game::RwLLLink* link = end->next; link != end; link = link->next) {
        const auto* atomic = reinterpret_cast<const game::RpAtomic*>(
            reinterpret_cast<const uint8_t*>(link) - offsetof(game::RpAtomic, inFrameList));
        if (atomic->object.type == kObjectTypeAtomic) {
            children.push_back(AtomicBlock(atomic));
        }
    }
    for (game::RwFrame* child = frame->child; child; child = child->next) {
        children.push_back(FrameBlock(child));
    }
    std::sort(children.begin(), children.end());
    for (const Lines& child : children) {
        Indent(lines, child, "  ");
    }
    return lines;
}

void DumpVehicleStructure(void* modelInfo) {
    const auto* base = static_cast<const uint8_t*>(modelInfo);
    core::Log("doors=%u", base[game::kVehicleNumDoors]);
    const auto* structure = *reinterpret_cast<const uint8_t* const*>(base + game::kVehicleStructure);
    if (!structure) {
        return;
    }
    core::Log("extras=%u damageable=0x%08X", structure[game::kStructNumExtras],
              *reinterpret_cast<const uint32_t*>(structure + game::kStructDamageableMask));
    const auto* dummies = reinterpret_cast<const game::RwV3d*>(structure);
    for (size_t i = 0; i < game::kStructDummyCount; ++i) {
        core::Log("dummy %u %s", static_cast<unsigned>(i), Vector(dummies[i]).c_str());
    }
    for (size_t i = 0; i < game::kStructUpgradeCount; ++i) {
        const uint8_t* upgrade = structure + game::kStructUpgrades + i * game::kUpgradeSize;
        const auto* position = reinterpret_cast<const game::RwV3d*>(upgrade);
        const int32_t parent = *reinterpret_cast<const int32_t*>(upgrade + game::kUpgradeParent);
        core::Log("upgrade %u %s parent=%d", static_cast<unsigned>(i), Vector(*position).c_str(),
                  parent);
    }
}

void DumpDictionary(int32_t index) {
    game::RwTexDictionary* dictionary = game::TxdDictionary(index);
    if (!dictionary) {
        core::Log("txd %d: not loaded", index);
        return;
    }
    Lines lines;
    const game::RwLLLink* end = &dictionary->texturesInDict.link;
    for (const game::RwLLLink* link = end->next; link != end; link = link->next) {
        auto* texture = reinterpret_cast<game::RwTexture*>(
            reinterpret_cast<uint8_t*>(const_cast<game::RwLLLink*>(link)) -
            offsetof(game::RwTexture, inDictionary));
        game::RwRaster* raster = texture->raster;
        lines.push_back(Format("texture %s %dx%d format=0x%02X levels=%d filter=0x%04X",
                               texture->name, raster ? raster->width : 0,
                               raster ? raster->height : 0, raster ? raster->format : 0,
                               raster ? game::RwRasterGetNumLevels(raster) : 0,
                               texture->filterAddressing));
    }
    std::sort(lines.begin(), lines.end());
    core::Log("txd %d: %u textures", index, static_cast<unsigned>(lines.size()));
    for (const std::string& line : lines) {
        core::Log("  %s", line.c_str());
    }
}

}  // namespace

void DumpVehicleModel(int32_t modelId) {
    void* modelInfo = game::ModelInfo(modelId);
    game::RpClump* clump = modelInfo ? game::ModelClump(modelInfo) : nullptr;
    core::Log("--- dump begin: model %d ---", modelId);
    if (clump) {
        auto* root = static_cast<game::RwFrame*>(clump->object.parent);
        for (const std::string& line : FrameBlock(root)) {
            core::Log("%s", line.c_str());
        }
        DumpVehicleStructure(modelInfo);
        DumpDictionary(game::ModelTxdIndex(modelInfo));
    } else {
        core::Log("model %d is not loaded", modelId);
    }
    core::Log("--- dump end ---");
}

}  // namespace selftest
