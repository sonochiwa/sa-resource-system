#include "converter/clump_validation.h"

#include "converter/ascii_text.h"
#include "converter/formats/gta_plugins.h"
#include "converter/rw_ids.h"

#include <vector>

namespace {

constexpr ParserId kId = ParserId::Clumps;

std::string FrameName(const formats::DffClump& clump, int32_t frame) {
    for (const formats::PluginChunk& plugin : clump.frames[frame].plugins) {
        formats::NodeName node;
        if (plugin.id == kPluginNodeName && formats::ParseNodeName(plugin.data, node).Ok()) {
            return ToLowerAscii(node.name);
        }
    }
    return "(unnamed)";
}

// Atomic frame names of a clump, such as "normal" for a clothes clump.
std::string ClumpLabel(const formats::DffClump& clump) {
    std::string label;
    for (const formats::DffAtomic& atomic : clump.atomics) {
        label += (label.empty() ? "" : "+") + FrameName(clump, atomic.frame);
    }
    return label.empty() ? "(no atomics)" : label;
}

formats::ParseStatus CompareWithLibrw(const formats::DffClump& clump,
                                      const LibrwClumpShape& shape, size_t index) {
    if (clump.atomics.size() != shape.atomics.size()) {
        return formats::InvalidStatus("clump " + std::to_string(index) + ": " +
                                      std::to_string(clump.atomics.size()) +
                                      " atomics, librw read " +
                                      std::to_string(shape.atomics.size()));
    }
    for (size_t i = 0; i < clump.atomics.size(); ++i) {
        const formats::DffGeometry& geometry = clump.geometries[clump.atomics[i].geometry];
        const LibrwGeometryShape& read = shape.atomics[i];
        if (geometry.vertices != read.vertices || geometry.triangles != read.triangles) {
            return formats::InvalidStatus(
                "clump " + std::to_string(index) + " atomic " + std::to_string(i) + ": " +
                std::to_string(geometry.vertices) + "/" + std::to_string(geometry.triangles) +
                " vertices/triangles, librw read " + std::to_string(read.vertices) + "/" +
                std::to_string(read.triangles));
        }
    }
    return formats::ParseStatus{};
}

struct TopologyMatch {
    bool counts = true;
    bool triangles = true;
    bool texCoords = true;
    bool skin = true;
    bool positionsDiffer = false;
    bool vertexKeysUnordered = true;
    bool trianglesUnordered = true;
};

TopologyMatch CompareTopology(const LibrwClumpShape& base, const LibrwClumpShape& other) {
    TopologyMatch match;
    if (base.atomics.size() != other.atomics.size()) {
        return TopologyMatch{false, false, false, false, true, false, false};
    }
    for (size_t i = 0; i < base.atomics.size(); ++i) {
        const LibrwGeometryShape& a = base.atomics[i];
        const LibrwGeometryShape& b = other.atomics[i];
        match.counts = match.counts && a.vertices == b.vertices && a.triangles == b.triangles &&
                       a.materials == b.materials;
        match.triangles = match.triangles && a.triangleHash == b.triangleHash;
        match.texCoords = match.texCoords && a.texCoordHash == b.texCoordHash;
        match.skin = match.skin && a.skinned == b.skinned && a.skinHash == b.skinHash;
        match.positionsDiffer = match.positionsDiffer || a.positionHash != b.positionHash;
        match.vertexKeysUnordered =
            match.vertexKeysUnordered && a.vertexKeySetHash == b.vertexKeySetHash;
        match.trianglesUnordered =
            match.trianglesUnordered && a.triangleSetHash == b.triangleSetHash;
    }
    return match;
}

void TallyMatch(FormatStats& stats, const std::string& pair, const TopologyMatch& match) {
    stats.Tally(kId, pair + ": same vertex, triangle and material counts", YesNo(match.counts));
    stats.Tally(kId, pair + ": same triangle list", YesNo(match.triangles));
    stats.Tally(kId, pair + ": same texture coordinates", YesNo(match.texCoords));
    stats.Tally(kId, pair + ": same skin weights", YesNo(match.skin));
    stats.Tally(kId, pair + ": different positions", YesNo(match.positionsDiffer));
    stats.Tally(kId, pair + ": same texture coordinates and skin data in some vertex order",
                YesNo(match.vertexKeysUnordered));
    stats.Tally(kId, pair + ": same triangles in some vertex and triangle order",
                YesNo(match.trianglesUnordered));
    const bool morphable = match.counts && match.triangles && match.texCoords && match.skin;
    stats.Tally(kId, pair + ": usable as a morph target as stored", YesNo(morphable));
}

// Compares every other clump with the clump whose atomic is named "normal",
// the base mesh the game blends the others into; the first clump otherwise.
void CheckMorphClumps(FormatStats& stats, const std::string& file, const formats::DffFile& dff,
                      const LibrwClumpLoad& librw) {
    std::string labels;
    size_t base = 0;
    for (size_t i = 0; i < dff.clumps.size(); ++i) {
        const std::string label = ClumpLabel(dff.clumps[i]);
        labels += (labels.empty() ? "" : ", ") + label;
        base = label == "normal" ? i : base;
    }
    stats.Tally(kId, "atomic names of multi-clump files, in file order", labels);
    if (!librw.ok || librw.clumps.size() != dff.clumps.size()) {
        return;
    }
    const std::string baseLabel = ClumpLabel(dff.clumps[base]);
    for (size_t i = 0; i < dff.clumps.size(); ++i) {
        if (i == base) {
            continue;
        }
        const TopologyMatch match = CompareTopology(librw.clumps[base], librw.clumps[i]);
        TallyMatch(stats, ClumpLabel(dff.clumps[i]) + " vs " + baseLabel, match);
        if (!match.counts || !match.triangles || !match.texCoords || !match.skin) {
            stats.Tally(kId, "files with a clump that differs from normal in more than positions",
                        file);
        }
    }
}

}

void CheckClumps(FormatStats& stats, const std::string& file, const formats::DffFile& dff,
                 const LibrwClumpLoad& librw) {
    stats.CountInput(kId, file);
    stats.AddItems(kId, dff.clumps.size());
    stats.Tally(kId, "clumps per file", std::to_string(dff.clumps.size()));
    if (librw.ok) {
        stats.Tally(kId, "librw read every clump", YesNo(librw.clumps.size() == dff.clumps.size()));
        for (size_t i = 0; i < dff.clumps.size() && i < librw.clumps.size(); ++i) {
            if (!stats.Record(kId, file, CompareWithLibrw(dff.clumps[i], librw.clumps[i], i))) {
                break;
            }
        }
    }
    if (dff.clumps.size() > 1) {
        CheckMorphClumps(stats, file, dff, librw);
    }
}
