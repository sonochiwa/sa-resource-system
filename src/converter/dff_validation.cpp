#include "converter/dff_validation.h"

#include "converter/clump_validation.h"
#include "converter/collision_validation.h"
#include "converter/effect_validation.h"
#include "converter/formats/dff_structure.h"
#include "converter/plugin_validation.h"
#include "converter/rw_ids.h"

namespace {

void CheckGeometry(FormatStats& stats, const std::string& file,
                   const formats::DffGeometry& geometry) {
    for (const formats::PluginChunk& plugin : geometry.plugins) {
        if (plugin.id == kPluginNightVertexColours) {
            CheckNightVertexColours(stats, file, plugin.data, geometry.vertices);
        } else if (plugin.id == kPluginBreakableModel) {
            CheckBreakable(stats, file, plugin.data);
        } else if (plugin.id == kPlugin2dEffect) {
            CheckEffects2d(stats, file, plugin.data);
        }
    }
    for (const formats::DffMaterial& material : geometry.materials) {
        for (const formats::PluginChunk& plugin : material.plugins) {
            if (plugin.id == kPluginReflectionMaterial) {
                CheckReflectionMaterial(stats, file, plugin.data);
            } else if (plugin.id == kPluginSpecularMaterial) {
                CheckSpecularMaterial(stats, file, plugin.data);
            } else if (plugin.id == kPluginMaterialEffects) {
                CheckMaterialEffects(stats, file, plugin.data);
            }
        }
    }
}

void CheckClumpPlugins(FormatStats& stats, const std::string& file,
                       const formats::DffClump& clump) {
    for (const formats::DffFrame& frame : clump.frames) {
        for (const formats::PluginChunk& plugin : frame.plugins) {
            if (plugin.id == kPluginNodeName) {
                CheckNodeName(stats, file, plugin.data);
            }
        }
    }
    for (const formats::DffGeometry& geometry : clump.geometries) {
        CheckGeometry(stats, file, geometry);
    }
    for (const formats::DffAtomic& atomic : clump.atomics) {
        for (const formats::PluginChunk& plugin : atomic.plugins) {
            if (plugin.id == kPluginPipelineSet) {
                CheckPipelineSet(stats, file, plugin.data);
            } else if (plugin.id == kPluginMaterialEffects) {
                CheckAtomicMaterialEffects(stats, file, plugin.data);
            }
        }
    }
    for (const formats::PluginChunk& plugin : clump.plugins) {
        if (plugin.id == kPluginCollisionModel) {
            CheckDffCollision(stats, file, plugin.data);
        }
    }
}

}

void CheckDff(FormatStats& stats, const std::string& file, formats::ByteSpan bytes,
              const LibrwClumpLoad& librw) {
    stats.CountInput(ParserId::DffStructure, file);
    formats::DffFile dff;
    if (!stats.Record(ParserId::DffStructure, file, formats::ReadDffFile(bytes, dff))) {
        return;
    }
    stats.AddItems(ParserId::DffStructure, dff.clumps.size());
    if (dff.hasUvAnimations) {
        CheckUvAnimDictionary(stats, file, dff.uvAnimations);
    }
    for (const formats::DffClump& clump : dff.clumps) {
        CheckClumpPlugins(stats, file, clump);
    }
    CheckClumps(stats, file, dff, librw);
}
