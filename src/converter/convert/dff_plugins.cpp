#include "converter/convert/dff_plugins.h"

#include "converter/formats/collision.h"
#include "converter/rw_ids.h"

namespace convert {

namespace {

// Plugins whose content is derived again at load and needs no field.
constexpr uint32_t kPluginRightToRender = 0x1F;
constexpr uint32_t kPluginBinMesh = 0x50E;

std::string Where(const char* object, size_t index) {
    return std::string(object) + " " + std::to_string(index);
}

bool Check(const formats::ParseStatus& status, const std::string& where, const char* what,
           std::string& error) {
    if (status.Ok()) {
        return true;
    }
    error = where + ": " + what + ": " + status.message;
    return false;
}

void NoteUnsupported(SourceModel& model, const std::string& where, uint32_t id) {
    model.unsupported.push_back(where + ": plugin " + ChunkLabel(id) + " is not converted");
}

}

bool ReadFramePlugins(const formats::DffFrame& frame, size_t index, SourceModel& model,
                      std::string& error) {
    SourceFrame& target = model.frames[index];
    for (const formats::PluginChunk& plugin : frame.plugins) {
        if (plugin.id == kPluginNodeName) {
            formats::NodeName name;
            if (!Check(formats::ParseNodeName(plugin.data, name), Where("frame", index),
                       "node name", error)) {
                return false;
            }
            target.name = name.name;
        } else if (plugin.id == kPluginHAnim) {
            target.hasHAnim = true;
            if (!Check(formats::ParseHAnimFrame(plugin.data, target.hanim), Where("frame", index),
                       "HAnim", error)) {
                return false;
            }
        } else {
            NoteUnsupported(model, Where("frame", index), plugin.id);
        }
    }
    return true;
}

bool ReadGeometryPlugins(const formats::DffGeometry& geometry, size_t index, SourceModel& model,
                         std::string& error) {
    SourceGeometry& target = model.geometries[index];
    const std::string where = Where("geometry", index);
    for (const formats::PluginChunk& plugin : geometry.plugins) {
        formats::ParseStatus status;
        if (plugin.id == kPluginNightVertexColours) {
            status = formats::ParseNightVertexColours(plugin.data, geometry.vertices, target.night);
        } else if (plugin.id == kPlugin2dEffect) {
            status = formats::ParseEffects2d(plugin.data, target.effects);
        } else if (plugin.id == kPluginBreakableModel) {
            status = formats::ParseBreakable(plugin.data, target.breakable);
        } else if (plugin.id == kPluginSkin) {
            target.hasSkin = true;
            status = formats::ParseSkin(plugin.data, geometry.vertices, target.skin);
        } else if (plugin.id != kPluginBinMesh) {
            NoteUnsupported(model, where, plugin.id);
        }
        if (!Check(status, where, ChunkLabel(plugin.id).c_str(), error)) {
            return false;
        }
    }
    return true;
}

bool ReadMaterialPlugins(const formats::PluginList& plugins, SourceMaterial& material,
                         const std::string& where, SourceModel& model, std::string& error) {
    for (const formats::PluginChunk& plugin : plugins) {
        formats::ParseStatus status;
        if (plugin.id == kPluginMaterialEffects) {
            material.hasEffects = true;
            status = formats::ParseMaterialEffects(plugin.data, material.effects);
        } else if (plugin.id == kPluginReflectionMaterial) {
            material.hasReflection = true;
            status = formats::ParseReflectionMaterial(plugin.data, material.reflection);
        } else if (plugin.id == kPluginSpecularMaterial) {
            material.hasSpecularMaterial = true;
            status = formats::ParseSpecularMaterial(plugin.data, material.specularMaterial);
        } else if (plugin.id == kPluginUvAnimation) {
            status = formats::ParseUvAnimMaterial(plugin.data, material.uvAnimations);
        } else {
            NoteUnsupported(model, where, plugin.id);
        }
        if (!Check(status, where, ChunkLabel(plugin.id).c_str(), error)) {
            return false;
        }
    }
    return true;
}

bool ReadAtomicPlugins(const formats::DffAtomic& atomic, size_t index, SourceModel& model,
                       std::string& error) {
    SourceAtomic& target = model.atomics[index];
    const std::string where = Where("atomic", index);
    for (const formats::PluginChunk& plugin : atomic.plugins) {
        formats::ParseStatus status;
        if (plugin.id == kPluginPipelineSet) {
            target.hasPipeline = true;
            status = formats::ParsePipelineSet(plugin.data, target.pipeline);
        } else if (plugin.id == kPluginMaterialEffects) {
            // The atomic's MatFX switch follows from its materials' effects.
            bool enabled = false;
            status = formats::ParseAtomicMaterialEffects(plugin.data, enabled);
        } else if (plugin.id != kPluginRightToRender) {
            NoteUnsupported(model, where, plugin.id);
        }
        if (!Check(status, where, ChunkLabel(plugin.id).c_str(), error)) {
            return false;
        }
    }
    return true;
}

bool ReadClumpPlugins(const formats::DffClump& clump, SourceModel& model, std::string& error) {
    for (const formats::PluginChunk& plugin : clump.plugins) {
        if (plugin.id != kPluginCollisionModel) {
            NoteUnsupported(model, "clump", plugin.id);
            continue;
        }
        model.hasCollision = true;
        formats::ParseStatus status;
        if (formats::StartsWithColFourCC(plugin.data)) {
            size_t entrySize = 0;
            status = formats::ParseColModel(plugin.data, model.collision, entrySize);
            if (status.Ok() && entrySize != plugin.data.size) {
                status = formats::InvalidStatus(std::to_string(plugin.data.size - entrySize) +
                                                " bytes after the collision entry");
            }
        } else {
            status = formats::ParseHeaderlessColModel(plugin.data, model.collision);
        }
        if (!Check(status, "clump", "collision model", error)) {
            return false;
        }
    }
    return true;
}

}
