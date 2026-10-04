#include "converter/convert/dff_model.h"

#include "converter/convert/dff_plugins.h"
#include "converter/formats/dff_structure.h"
#include "model/mesh_data.h"

#pragma warning(push, 3)
#include <rw.h>
#pragma warning(pop)

namespace convert {

namespace {

struct CopyContext {
    const formats::DffClump* clump;
    SourceModel* model;
    size_t atomicsSeen = 0;
};

formats::Rgba ToRgba(const rw::RGBA& colour) {
    return formats::Rgba{colour.red, colour.green, colour.blue, colour.alpha};
}

formats::Vec3 ToVec3(const rw::V3d& vector) {
    return formats::Vec3{vector.x, vector.y, vector.z};
}

void CopyMaterial(const rw::Material* material, SourceMaterial& target) {
    target.colour = ToRgba(material->color);
    target.ambient = material->surfaceProps.ambient;
    target.specular = material->surfaceProps.specular;
    target.diffuse = material->surfaceProps.diffuse;
    if (material->texture != nullptr) {
        target.textured = true;
        target.texture = material->texture->name;
        target.filterAddressing = material->texture->filterAddressing;
    }
}

void CopyVertices(const rw::Geometry* geometry, SourceGeometry& target) {
    const size_t count = static_cast<size_t>(geometry->numVertices);
    const rw::MorphTarget& morph = geometry->morphTargets[0];
    for (size_t i = 0; i < count; ++i) {
        target.positions.push_back(ToVec3(morph.vertices[i]));
        if (morph.normals != nullptr) {
            target.normals.push_back(ToVec3(morph.normals[i]));
        }
        if (geometry->colors != nullptr) {
            target.prelight.push_back(ToRgba(geometry->colors[i]));
        }
        for (size_t set = 0; set < target.texCoords.size(); ++set) {
            if (static_cast<int>(set) < geometry->numTexCoordSets &&
                geometry->texCoords[set] != nullptr) {
                const rw::TexCoords& uv = geometry->texCoords[set][i];
                target.texCoords[set].push_back(formats::Vec2{uv.u, uv.v});
            }
        }
    }
}

void CopyMeshes(const rw::Geometry* geometry, SourceGeometry& target) {
    rw::MeshHeader* header = geometry->meshHeader;
    if (header == nullptr) {
        return;
    }
    target.stripMeshes = header->flags == rw::MeshHeader::TRISTRIP;
    const rw::Mesh* meshes = header->getMeshes();
    for (uint32_t m = 0; m < header->numMeshes; ++m) {
        SourceMesh mesh;
        for (int32_t slot = 0; slot < geometry->matList.numMaterials; ++slot) {
            if (geometry->matList.materials[slot] == meshes[m].material) {
                mesh.material = static_cast<uint16_t>(slot);
                break;
            }
        }
        mesh.indices.assign(meshes[m].indices, meshes[m].indices + meshes[m].numIndices);
        target.meshes.push_back(std::move(mesh));
    }
}

void CopyGeometry(const rw::Geometry* geometry, SourceGeometry& target) {
    target.texCoordSets = geometry->numTexCoordSets;
    target.morphTargets = geometry->numMorphTargets;
    if (geometry->numMorphTargets > 0) {
        CopyVertices(geometry, target);
    }
    for (int32_t i = 0; geometry->triangles != nullptr && i < geometry->numTriangles; ++i) {
        const rw::Triangle& triangle = geometry->triangles[i];
        target.triangles.push_back(
            SourceTriangle{{triangle.v[0], triangle.v[1], triangle.v[2]}, triangle.matId});
    }
    target.materials.resize(static_cast<size_t>(geometry->matList.numMaterials));
    for (size_t i = 0; i < target.materials.size(); ++i) {
        CopyMaterial(geometry->matList.materials[i], target.materials[i]);
    }
    CopyMeshes(geometry, target);
}

// librw keeps atomics in stream order, the order the structure parser lists them.
void VisitClump(rw::Clump* clump, void* context) {
    CopyContext& copy = *static_cast<CopyContext*>(context);
    std::vector<bool> copied(copy.model->geometries.size(), false);
    for (rw::LLLink* link = clump->atomics.link.next; link != clump->atomics.end();
         link = link->next) {
        const size_t index = copy.atomicsSeen++;
        const rw::Atomic* atomic = rw::Atomic::fromClump(link);
        if (index >= copy.clump->atomics.size() || atomic->geometry == nullptr) {
            continue;
        }
        const size_t geometry = static_cast<size_t>(copy.clump->atomics[index].geometry);
        if (!copied[geometry]) {
            CopyGeometry(atomic->geometry, copy.model->geometries[geometry]);
            copied[geometry] = true;
        }
    }
}

// Material slots may repeat an earlier slot; each slot gets the plugins of the
// material stored for it.
std::vector<const formats::PluginList*> SlotPlugins(const formats::DffGeometry& geometry) {
    std::vector<const formats::PluginList*> slots;
    size_t stored = 0;
    for (int32_t slot : geometry.materialSlots) {
        if (slot < 0) {
            slots.push_back(stored < geometry.materials.size()
                                ? &geometry.materials[stored++].plugins
                                : nullptr);
        } else {
            slots.push_back(slots[static_cast<size_t>(slot)]);
        }
    }
    return slots;
}

bool ReadObjectPlugins(const formats::DffClump& clump, SourceModel& model, std::string& error) {
    for (size_t i = 0; i < clump.frames.size(); ++i) {
        model.frames[i].parent = clump.frames[i].parent;
        model.frames[i].matrix = clump.frames[i].matrix;
        if (!ReadFramePlugins(clump.frames[i], i, model, error)) {
            return false;
        }
    }
    for (size_t g = 0; g < clump.geometries.size(); ++g) {
        SourceGeometry& geometry = model.geometries[g];
        geometry.format = clump.geometries[g].format;
        if (!ReadGeometryPlugins(clump.geometries[g], g, model, error)) {
            return false;
        }
        const std::vector<const formats::PluginList*> slots = SlotPlugins(clump.geometries[g]);
        for (size_t m = 0; m < slots.size() && m < geometry.materials.size(); ++m) {
            const std::string where = "geometry " + std::to_string(g) + " material " +
                                      std::to_string(m);
            if (slots[m] != nullptr &&
                !ReadMaterialPlugins(*slots[m], geometry.materials[m], where, model, error)) {
                return false;
            }
        }
    }
    for (size_t a = 0; a < clump.atomics.size(); ++a) {
        model.atomics[a].frame = clump.atomics[a].frame;
        model.atomics[a].geometry = clump.atomics[a].geometry;
        if (!ReadAtomicPlugins(clump.atomics[a], a, model, error)) {
            return false;
        }
    }
    return ReadClumpPlugins(clump, model, error);
}

}

bool LoadSourceModel(LibrwSession& session, std::vector<uint8_t>& bytes, SourceModel& model,
                     std::string& error) {
    formats::DffFile dff;
    const formats::ParseStatus status = formats::ReadDffFile({bytes.data(), bytes.size()}, dff);
    if (!status.Ok()) {
        error = "DFF structure: " + status.message;
        return false;
    }
    if (dff.clumps.size() != 1) {
        error = "expected one clump, found " + std::to_string(dff.clumps.size());
        return false;
    }
    const formats::DffClump& clump = dff.clumps[0];
    model.frames.resize(clump.frames.size());
    model.geometries.resize(clump.geometries.size());
    model.atomics.resize(clump.atomics.size());
    model.hasUvAnimations = dff.hasUvAnimations;
    if (dff.hasUvAnimations) {
        const formats::ParseStatus uvStatus =
            formats::ParseUvAnimDictionary(dff.uvAnimations, model.uvAnimationDictionary);
        if (!uvStatus.Ok()) {
            error = "UV animation dictionary: " + uvStatus.message;
            return false;
        }
    }
    model.lights = clump.lights;
    CopyContext copy{&clump, &model};
    const LibrwLoad load = session.VisitClump(bytes, VisitClump, &copy);
    if (!load.ok) {
        error = "librw: " + load.error;
        return false;
    }
    if (copy.atomicsSeen != clump.atomics.size()) {
        error = "librw read " + std::to_string(copy.atomicsSeen) + " atomics, the file has " +
                std::to_string(clump.atomics.size());
        return false;
    }
    return ReadObjectPlugins(clump, model, error);
}

std::vector<SourceTriangle> DrawnTriangles(const SourceGeometry& geometry) {
    if (geometry.meshes.empty()) {
        return geometry.triangles;
    }
    std::vector<SourceTriangle> triangles;
    for (const SourceMesh& mesh : geometry.meshes) {
        model::MeshPart part;
        part.material = mesh.material;
        part.strip = geometry.stripMeshes;
        part.indices.assign(mesh.indices.begin(), mesh.indices.end());
        for (const model::Triangle& triangle : model::PartTriangles(part)) {
            triangles.push_back({{static_cast<uint16_t>(triangle.vertices[0]),
                                  static_cast<uint16_t>(triangle.vertices[1]),
                                  static_cast<uint16_t>(triangle.vertices[2])},
                                 mesh.material});
        }
    }
    return triangles;
}

void NoteClumpLights(const SourceModel& model, std::vector<std::string>& notes) {
    if (model.lights > 0) {
        notes.push_back(std::to_string(model.lights) +
                        " clump lights dropped; the game never puts a model clump into a world, "
                        "where a light acts");
    }
}

}
