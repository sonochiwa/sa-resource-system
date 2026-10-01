#include "autotest/clump_dump.h"

#include "autotest/geometry_sets.h"
#include "game/addresses.h"
#include "game/debug_addresses.h"
#include "game/game_api.h"
#include "game/plugin_types.h"
#include "game/rw_api.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>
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

game::RwV3d Rotate(const game::RwMatrix& m, const game::RwV3d& v) {
    return {m.right.x * v.x + m.up.x * v.y + m.at.x * v.z,
            m.right.y * v.x + m.up.y * v.y + m.at.y * v.z,
            m.right.z * v.x + m.up.z * v.y + m.at.z * v.z};
}

game::RwV3d Place(const game::RwMatrix& m, const game::RwV3d& v) {
    const game::RwV3d r = Rotate(m, v);
    return {r.x + m.pos.x, r.y + m.pos.y, r.z + m.pos.z};
}

game::RwMatrix Compose(const game::RwMatrix& parent, const game::RwMatrix& local) {
    game::RwMatrix result = local;
    result.right = Rotate(parent, local.right);
    result.up = Rotate(parent, local.up);
    result.at = Rotate(parent, local.at);
    result.pos = Place(parent, local.pos);
    return result;
}

game::RwMatrix IdentityMatrix() {
    game::RwMatrix m = {};
    m.right.x = m.up.y = m.at.z = 1.0f;
    return m;
}

// Positions and normals in model space, so atomics compare wherever their frame sits.
void AddCorner(const game::RpGeometry* geometry, const game::RwMatrix& world, uint16_t index,
               CornerSums& sums) {
    const game::RwV3d p = Place(world, geometry->morphTarget[0].verts[index]);
    const double values[3] = {p.x, p.y, p.z};
    for (int i = 0; i < 3; ++i) {
        sums.position[i] += values[i];
        sums.cross[i] += values[i] * values[(i + 1) % 3];
    }
    if (const game::RwV3d* normals = geometry->morphTarget[0].normals) {
        const game::RwV3d n = Rotate(world, normals[index]);
        sums.normal[0] += n.x;
        sums.normal[1] += n.y;
        sums.normal[2] += n.z;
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

std::string CornerLine(const game::RpGeometry* geometry, const game::RwMatrix& world) {
    CornerSums sums;
    for (int32_t i = 0; i < geometry->numTriangles; ++i) {
        const game::RpTriangle& triangle = geometry->triangles[i];
        for (const uint16_t corner : triangle.vertIndex) {
            AddCorner(geometry, world, corner, sums);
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

// The texture of the Reflection Material plugin data, which the vehicle and
// building pipelines read for any material in them; the stream reader
// (0x5D9660) stores the chunk's sixth word there.
std::string ReflectionTexture(const game::RpMaterial* material) {
    const auto offset = *reinterpret_cast<const int32_t*>(game::kEnvMapPluginOffset);
    const uint8_t* data = nullptr;
    std::memcpy(&data, reinterpret_cast<const uint8_t*>(material) + offset, sizeof(data));
    const game::RwTexture* texture = nullptr;
    if (data) {
        std::memcpy(&texture, data + game::kReflectionTexture, sizeof(texture));
    }
    return texture ? texture->name : "-";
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
    line += " surface=" + Exact(surface.ambient) + "," + Exact(surface.diffuse) + "," +
            Exact(surface.specular) + Format(" tris=%d", triangles);
    if (game::RpMatFXMaterialGetEffects(material) == game::kMatFxEnvMap) {
        const game::RwTexture* env = game::RpMatFXMaterialGetEnvMapTexture(material);
        line += Format(" env=%s coef=", env ? env->name : "-") +
                Exact(game::RpMatFXMaterialGetEnvMapCoefficient(material));
    }
    game::ReflectionData reflection = {};
    if (game::MaterialReflection(material, reflection)) {
        line += Format(" refl=%d,%d,%d,%d,%u", reflection.scaleX, reflection.scaleY,
                       reflection.transScaleX, reflection.transScaleY, reflection.shininess) +
                "," + ReflectionTexture(material);
    }
    float specularity = 0.0f;
    const game::RwTexture* specular = nullptr;
    if (game::MaterialSpecular(material, specularity, specular)) {
        line += " spec=" + Exact(specularity) + Format(" %s", specular ? specular->name : "-");
    }
    return line;
}

Lines GeometryBlock(const game::RpGeometry* geometry, const game::RwMatrix& world) {
    const game::RwSphere& sphere = geometry->morphTarget[0].boundingSphere;
    Lines lines = {Format("  geometry flags=0x%08X verts=%d tris=%d uvsets=%d materials=%d",
                          geometry->flags, geometry->numVertices, geometry->numTriangles,
                          geometry->numTexCoordSets, geometry->matList.numMaterials) +
                   " sphere=" + ExactVector(sphere.center) + " r=" + Exact(sphere.radius)};
    if (const uint32_t effects = game::Geometry2dfxCount(geometry)) {
        lines.back() += Format(" 2dfx=%u", effects);
    }
    const Lines sets = GeometrySetLines(geometry);
    lines.insert(lines.end(), sets.begin(), sets.end());
    lines.push_back(CornerLine(geometry, world));
    std::vector<int32_t> perMaterial(static_cast<size_t>(geometry->matList.numMaterials), 0);
    for (int32_t i = 0; i < geometry->numTriangles; ++i) {
        const uint16_t slot = geometry->triangles[i].matIndex;
        if (slot < perMaterial.size()) {
            ++perMaterial[slot];
        }
    }
    for (int32_t i = 0; i < geometry->matList.numMaterials; ++i) {
        lines.push_back("  " + MaterialLine(geometry->matList.materials[i],
                                            perMaterial[static_cast<size_t>(i)]));
    }
    return lines;
}

std::string MatrixText(const game::RwMatrix& m) {
    return " pos=" + ExactVector(m.pos) + " right=" + ExactVector(m.right) +
           " up=" + ExactVector(m.up) + " at=" + ExactVector(m.at);
}

// A render callback of gta_sa.exe as its address; one of another module as
// module+offset, since modules load at other addresses in every run.
std::string CallbackText(const void* callback) {
    HMODULE module = nullptr;
    wchar_t path[MAX_PATH] = {};
    if (!callback ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCWSTR>(callback), &module) ||
        module == GetModuleHandleW(nullptr) || !GetModuleFileNameW(module, path, MAX_PATH)) {
        return Format("0x%08X", reinterpret_cast<uintptr_t>(callback));
    }
    std::wstring name = path;
    name = name.substr(name.find_last_of(L'\\') + 1);
    std::replace(name.begin(), name.end(), L' ', L'_');
    return Format("%ls+0x%X", name.c_str(),
                  static_cast<unsigned>(reinterpret_cast<uintptr_t>(callback) -
                                        reinterpret_cast<uintptr_t>(module)));
}

Lines AtomicLines(const game::RpAtomic* atomic, const game::RwMatrix& world) {
    Lines lines = {Format("atomic flags=0x%02X vis=0x%04X render=", atomic->object.flags,
                          game::AtomicVisibilityFlags(atomic)) +
                   CallbackText(reinterpret_cast<const void*>(atomic->renderCallBack)) +
                   Format(" pipe=0x%08X", reinterpret_cast<uintptr_t>(atomic->pipeline))};
    if (atomic->geometry) {
        const Lines geometry = GeometryBlock(atomic->geometry, world);
        lines.insert(lines.end(), geometry.begin(), geometry.end());
    }
    return lines;
}

Lines FrameTree(game::RwFrame* frame, const game::RwMatrix& parentWorld) {
    const game::RwMatrix world = Compose(parentWorld, frame->modelling);
    Lines lines = {Format("frame %s id=%d", game::FrameName(frame),
                          game::FrameHierarchyId(frame)) +
                   MatrixText(frame->modelling)};
    const game::RwLLLink* end = &frame->objectList.link;
    for (const game::RwLLLink* link = end->next; link != end; link = link->next) {
        const auto* atomic = reinterpret_cast<const game::RpAtomic*>(
            reinterpret_cast<const uint8_t*>(link) - offsetof(game::RpAtomic, inFrameList));
        if (atomic->object.type == kObjectTypeAtomic) {
            Indent(lines, AtomicLines(atomic, world), "  ");
        }
    }
    for (game::RwFrame* child = frame->child; child; child = child->next) {
        Indent(lines, FrameTree(child, world), "  ");
    }
    return lines;
}

}  // namespace

Lines FrameBlock(game::RwFrame* root) {
    return FrameTree(root, IdentityMatrix());
}

Lines DetachedAtomicBlock(const game::RpAtomic* atomic) {
    const auto* frame = static_cast<const game::RwFrame*>(atomic->object.parent);
    const game::RwMatrix world = frame ? frame->modelling : IdentityMatrix();
    Lines lines = {frame ? "frame" + MatrixText(frame->modelling) : "no frame"};
    Indent(lines, AtomicLines(atomic, world), "  ");
    return lines;
}

Lines ClumpAtomicOrder(const game::RpClump* clump) {
    constexpr size_t kPerLine = 40;
    Lines lines;
    size_t onLine = 0;
    const game::RwLLLink* end = &clump->atomicList.link;
    for (const game::RwLLLink* link = end->next; link != end; link = link->next) {
        const auto* atomic = reinterpret_cast<const game::RpAtomic*>(
            reinterpret_cast<const uint8_t*>(link) - offsetof(game::RpAtomic, inClumpLink));
        const auto* frame = static_cast<const game::RwFrame*>(atomic->object.parent);
        if (lines.empty() || onLine == kPerLine) {
            lines.push_back("clump atomics ");
            onLine = 0;
        }
        lines.back() += std::string(onLine++ ? "," : "") + (frame ? game::FrameName(frame) : "-");
    }
    return lines.empty() ? Lines{"clump atomics none"} : lines;
}

}  // namespace autotest
