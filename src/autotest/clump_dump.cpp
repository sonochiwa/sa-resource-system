#include "autotest/clump_dump.h"

#include "game/game_api.h"
#include "game/rw_api.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace autotest {
namespace {

// rpATOMIC, the object type of atomics in a frame's object list.
constexpr uint8_t kObjectTypeAtomic = 1;

struct CornerSums {
    double position[3] = {};
    double cross[3] = {};
    double normal[3] = {};
    double uv[2][2] = {};
    double colour[4] = {};
    double winding = 0.0;
    size_t corners = 0;
    size_t faces = 0;
};

game::RwV3d Subtract(const game::RwV3d& a, const game::RwV3d& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

void AddCorner(const game::RpGeometry* geometry, uint16_t index, CornerSums& sums) {
    const game::RwV3d& p = geometry->morphTarget[0].verts[index];
    const double values[3] = {p.x, p.y, p.z};
    for (int i = 0; i < 3; ++i) {
        sums.position[i] += values[i];
        sums.cross[i] += values[i] * values[(i + 1) % 3];
    }
    if (const game::RwV3d* normals = geometry->morphTarget[0].normals) {
        sums.normal[0] += normals[index].x;
        sums.normal[1] += normals[index].y;
        sums.normal[2] += normals[index].z;
    }
    for (int set = 0; set < geometry->numTexCoordSets && set < 2; ++set) {
        sums.uv[set][0] += geometry->texCoords[set][index].u;
        sums.uv[set][1] += geometry->texCoords[set][index].v;
    }
    if (geometry->preLitLum) {
        const game::RwRGBA& c = geometry->preLitLum[index];
        sums.colour[0] += c.red;
        sums.colour[1] += c.green;
        sums.colour[2] += c.blue;
        sums.colour[3] += c.alpha;
    }
    ++sums.corners;
}

// +1 when a face's winding agrees with its vertex normals, -1 when it opposes them.
void AddWinding(const game::RpGeometry* geometry, const game::RpTriangle& triangle,
                CornerSums& sums) {
    const game::RwV3d* normals = geometry->morphTarget[0].normals;
    const game::RwV3d* verts = geometry->morphTarget[0].verts;
    if (!normals) {
        return;
    }
    const game::RwV3d a = Subtract(verts[triangle.vertIndex[1]], verts[triangle.vertIndex[0]]);
    const game::RwV3d b = Subtract(verts[triangle.vertIndex[2]], verts[triangle.vertIndex[0]]);
    const double face[3] = {static_cast<double>(a.y) * b.z - static_cast<double>(a.z) * b.y,
                            static_cast<double>(a.z) * b.x - static_cast<double>(a.x) * b.z,
                            static_cast<double>(a.x) * b.y - static_cast<double>(a.y) * b.x};
    double dot = 0.0;
    for (const uint16_t corner : triangle.vertIndex) {
        const game::RwV3d& n = normals[corner];
        dot += face[0] * n.x + face[1] * n.y + face[2] * n.z;
    }
    if (dot != 0.0) {
        sums.winding += dot > 0.0 ? 1.0 : -1.0;
        ++sums.faces;
    }
}

std::string Averages(const double* values, int count, size_t divisor) {
    std::string text = "(";
    for (int i = 0; i < count; ++i) {
        text += (i ? " " : "") + Precise(divisor ? values[i] / static_cast<double>(divisor) : 0.0);
    }
    return text + ")";
}

std::string CornerLine(const game::RpGeometry* geometry) {
    CornerSums sums;
    for (int32_t i = 0; i < geometry->numTriangles; ++i) {
        const game::RpTriangle& triangle = geometry->triangles[i];
        for (const uint16_t corner : triangle.vertIndex) {
            AddCorner(geometry, corner, sums);
        }
        AddWinding(geometry, triangle, sums);
    }
    const size_t n = sums.corners;
    const double winding = sums.faces ? sums.winding / static_cast<double>(sums.faces) : 0.0;
    return "  corners pos=" + Averages(sums.position, 3, n) +
           " cross=" + Averages(sums.cross, 3, n) + " nrm=" + Averages(sums.normal, 3, n) +
           " uv0=" + Averages(sums.uv[0], 2, n) + " uv1=" + Averages(sums.uv[1], 2, n) +
           " col=" + Averages(sums.colour, 4, n) + " wind=" + Precise(winding);
}

std::string MaterialLine(const game::RpMaterial* material, int32_t triangles) {
    const game::RwRGBA& c = material->color;
    const game::RwTexture* texture = material->texture;
    std::string line = Format("material rgba=%u,%u,%u,%u tex=%s", c.red, c.green, c.blue,
                              c.alpha, texture ? texture->name : "-");
    if (texture) {
        line += Format("/0x%04X", texture->filterAddressing & 0xFFFF);
    }
    const game::RwSurfaceProperties& surface = material->surfaceProps;
    line += " surface=" + Number(surface.ambient) + "," + Number(surface.diffuse) + "," +
            Number(surface.specular) + Format(" tris=%d", triangles);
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

Lines GeometryBlock(const game::RpGeometry* geometry) {
    const game::RwSphere& sphere = geometry->morphTarget[0].boundingSphere;
    Lines lines = {Format("  geometry flags=0x%08X verts=%d tris=%d uvsets=%d materials=%d",
                          geometry->flags, geometry->numVertices, geometry->numTriangles,
                          geometry->numTexCoordSets, geometry->matList.numMaterials) +
                   " sphere=" + Vector(sphere.center) + " r=" + Number(sphere.radius)};
    lines.push_back(CornerLine(geometry));
    std::vector<int32_t> perMaterial(static_cast<size_t>(geometry->matList.numMaterials), 0);
    for (int32_t i = 0; i < geometry->numTriangles; ++i) {
        const uint16_t slot = geometry->triangles[i].matIndex;
        if (slot < perMaterial.size()) {
            ++perMaterial[slot];
        }
    }
    Lines materials;
    for (int32_t i = 0; i < geometry->matList.numMaterials; ++i) {
        materials.push_back("  " + MaterialLine(geometry->matList.materials[i],
                                                perMaterial[static_cast<size_t>(i)]));
    }
    std::sort(materials.begin(), materials.end());
    lines.insert(lines.end(), materials.begin(), materials.end());
    return lines;
}

std::string MatrixText(const game::RwMatrix& m) {
    return " pos=" + Vector(m.pos) + " right=" + Vector(m.right) + " up=" + Vector(m.up) +
           " at=" + Vector(m.at);
}

}  // namespace

Lines AtomicBlock(const game::RpAtomic* atomic) {
    Lines lines = {Format("atomic flags=0x%02X vis=0x%04X render=0x%08X pipe=0x%08X",
                          atomic->object.flags, game::AtomicVisibilityFlags(atomic),
                          reinterpret_cast<uintptr_t>(atomic->renderCallBack),
                          reinterpret_cast<uintptr_t>(atomic->pipeline))};
    if (atomic->geometry) {
        const Lines geometry = GeometryBlock(atomic->geometry);
        lines.insert(lines.end(), geometry.begin(), geometry.end());
    }
    return lines;
}

Lines DetachedAtomicBlock(const game::RpAtomic* atomic) {
    const auto* frame = static_cast<const game::RwFrame*>(atomic->object.parent);
    Lines lines = {frame ? "frame" + MatrixText(frame->modelling) : "no frame"};
    Indent(lines, AtomicBlock(atomic), "  ");
    return lines;
}

Lines FrameBlock(game::RwFrame* frame) {
    Lines lines = {Format("frame %s id=%d", game::FrameName(frame),
                          game::FrameHierarchyId(frame)) +
                   MatrixText(frame->modelling)};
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

}  // namespace autotest
