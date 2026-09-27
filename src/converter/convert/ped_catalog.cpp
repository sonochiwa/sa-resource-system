#include "converter/convert/ped_catalog.h"

#include "converter/ascii_text.h"
#include "converter/convert/ped_bones.h"
#include "converter/formats/dff_structure.h"
#include "converter/formats/skin_plugins.h"
#include "converter/ide_catalog.h"
#include "converter/rw_ids.h"

#include <set>

namespace convert {

namespace {

bool HasPlugin(const formats::PluginList& plugins, uint32_t id) {
    for (const formats::PluginChunk& plugin : plugins) {
        if (plugin.id == id) {
            return true;
        }
    }
    return false;
}

// Node count of the clump's HAnim hierarchy, 0 without one.
size_t HierarchyNodes(const formats::DffClump& clump) {
    for (const formats::DffFrame& frame : clump.frames) {
        for (const formats::PluginChunk& plugin : frame.plugins) {
            formats::HAnimFrame hanim;
            if (plugin.id == kPluginHAnim && formats::ParseHAnimFrame(plugin.data, hanim).Ok() &&
                !hanim.nodes.empty()) {
                return hanim.nodes.size();
            }
        }
    }
    return 0;
}

// Node count of the HAnim hierarchy of a DFF with one skinned clump; 0 for
// any other DFF.
size_t SkinnedHierarchyNodes(GameFiles& files, const std::string& entry) {
    std::vector<uint8_t> bytes;
    std::string error;
    formats::DffFile dff;
    if (!files.ReadImgEntry(entry, bytes, error) ||
        !formats::ReadDffFile({bytes.data(), bytes.size()}, dff).Ok() || dff.clumps.size() != 1) {
        return 0;
    }
    bool skinned = false;
    for (const formats::DffGeometry& geometry : dff.clumps[0].geometries) {
        skinned = skinned || HasPlugin(geometry.plugins, kPluginSkin);
    }
    return skinned ? HierarchyNodes(dff.clumps[0]) : 0;
}
bool AddIdePeds(GameFiles& files, std::vector<PedSource>& peds, std::vector<std::string>& skipped,
                std::string& error) {
    std::vector<PedDefinition> definitions;
    if (!LoadPedDefinitions(files, definitions, error)) {
        return false;
    }
    for (const PedDefinition& definition : definitions) {
        const std::string model = ToLowerAscii(definition.model);
        if (!files.HasImgEntry(model + ".dff")) {
            skipped.push_back(model + " (ID " + std::to_string(definition.id) +
                              "): no DFF in gta3.img; a slot the game fills at runtime");
            continue;
        }
        peds.push_back(PedSource{model, ToLowerAscii(definition.txd), false, definition});
    }
    return true;
}

}

bool ListPedSources(GameFiles& files, const std::filesystem::path& gameDir,
                    std::vector<PedSource>& peds, std::vector<std::string>& skipped,
                    std::string& error) {
    IdeCatalog catalog;
    if (!LoadIdeCatalog(gameDir, catalog, error) || !AddIdePeds(files, peds, skipped, error)) {
        return false;
    }
    std::set<std::string> named;
    for (const IdeModel& model : catalog.models) {
        named.insert(ToLowerAscii(model.model));
    }
    for (const std::string& entry : files.ImgEntryNames()) {
        std::string model;
        std::string extension;
        SplitFileName(entry, model, extension);
        if (extension != "dff" || named.count(model) != 0) {
            continue;
        }
        const size_t nodes = SkinnedHierarchyNodes(files, entry);
        if (nodes == kStockBoneCount) {
            peds.push_back(PedSource{model, model, true, PedDefinition{}});
        } else if (nodes > 0) {
            skipped.push_back(model + ": no IDE line, skinned, but its hierarchy has " +
                              std::to_string(nodes) + " nodes instead of the stock " +
                              std::to_string(kStockBoneCount));
        }
    }
    return true;
}

}
