#include "converter/validate/cutscene_checks.h"

#include "core/file.h"
#include "cutscene/clump_plan.h"
#include "model/mesh_data.h"
#include "ped/skin_stream.h"
#include "vfs/logical_path.h"

#include <cstdint>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace validate {
namespace {

constexpr char kDataDirectory[] = "cutscene";
// CCutsceneMgr::ms_cutsceneName is char[8].
constexpr size_t kMaxCutsceneName = 7;
constexpr size_t kMaxModelName = 23;
constexpr size_t kMaxTextKey = 7;
constexpr size_t kMaxVertices = 65535;

// The fixed arrays of CCutsceneMgr the parser fills.
struct Limit {
    const char* section;
    size_t count;
    size_t fields;
};
constexpr Limit kLimits[] = {
    {"model", 50, 3}, {"text", 64, 3}, {"uncompress", 8, 1}, {"attach", 50, 3},
    {"remove", 50, 4}, {"peffect", 8, 11}, {"extracol", 64, 1},
};

struct Cutscene {
    const vfs::FileEntry* cut = nullptr;
    const vfs::FileEntry* dat = nullptr;
    std::vector<const vfs::FileEntry*> others;
};

std::vector<std::string> Fields(const std::string& line) {
    std::string spaced = line;
    for (char& c : spaced) {
        c = c == ',' || c == '\t' || c == '\r' ? ' ' : c;
    }
    std::istringstream stream(spaced);
    std::vector<std::string> fields;
    for (std::string field; stream >> field;) {
        fields.push_back(field);
    }
    return fields;
}

const Limit* FindLimit(const std::string& section) {
    for (const Limit& limit : kLimits) {
        if (section == limit.section) {
            return &limit;
        }
    }
    return nullptr;
}

// The sections and lines CCutsceneMgr::LoadCutsceneData_preload parses; a
// line outside a section must start one, and each section ends with "end".
void CheckDefinition(const std::string& text, const std::string& subject, Report& report) {
    std::istringstream lines(text);
    std::string section;
    std::map<std::string, size_t> counts;
    size_t number = 0;
    for (std::string line; std::getline(lines, line);) {
        ++number;
        const std::vector<std::string> fields = Fields(line);
        if (fields.empty()) {
            continue;
        }
        const std::string where = subject + " line " + std::to_string(number);
        const std::string word = vfs::PathKey(fields[0]);
        if (section.empty()) {
            if (word != "info" && word != "motion" && !FindLimit(word)) {
                report.Error(where, "unknown section " + fields[0],
                             "use info, model, text, uncompress, attach, remove, peffect, "
                             "extracol or motion");
            }
            section = word;
            continue;
        }
        if (word == "end") {
            section.clear();
            continue;
        }
        if (section == "info" && (word != "offset" || fields.size() != 4)) {
            report.Error(where, "the info section holds one line \"offset x y z\"");
        }
        const Limit* limit = FindLimit(section);
        if (!limit) {
            continue;
        }
        const size_t entries = section == "model" ? fields.size() - 2 : 1;
        counts[section] += entries;
        if (fields.size() < limit->fields) {
            report.Error(where, section + " lines have " + std::to_string(limit->fields) +
                                    " fields; this one has " + std::to_string(fields.size()));
        } else if (section == "model" && fields[1].size() > kMaxModelName) {
            report.Error(where, "model name " + fields[1] + " is longer than 23 characters");
        } else if (section == "text" && fields[2].size() > kMaxTextKey) {
            report.Error(where, "text key " + fields[2] + " is longer than 7 characters");
        }
    }
    if (!section.empty()) {
        report.Error(subject, "section " + section + " has no end line");
    }
    for (const Limit& limit : kLimits) {
        if (counts[limit.section] > limit.count) {
            report.Error(subject, std::to_string(counts[limit.section]) + " " + limit.section +
                                      " entries; the cutscene manager holds " +
                                      std::to_string(limit.count));
        }
    }
}

bool HasLibrary(const vfs::FileIndex& index, const std::string& name) {
    for (const vfs::AssetEntry& entry : index.Assets()) {
        if (vfs::PathKey(vfs::LastSegment(entry.path)) == name &&
            vfs::PathKey(entry.path).rfind("anims/", 0) == 0) {
            return true;
        }
    }
    return false;
}

void CheckCutscene(const CheckContext& context, const std::string& name,
                   const Cutscene& cutscene) {
    Report& report = context.report;
    if (name.size() > kMaxCutsceneName) {
        report.Error("", "the cutscene name is longer than 7 characters; the cutscene manager "
                         "keeps 7",
                     "rename the folder and its files");
    }
    for (const vfs::FileEntry* other : cutscene.others) {
        report.Warning(other->path, "not a file of the cutscene; ignored",
                       "name the files " + name + ".cut and " + name + ".dat");
    }
    if (!cutscene.cut) {
        report.Warning("", "no " + name + ".cut: the cutscene creates no objects");
    } else {
        std::vector<uint8_t> bytes;
        if (!core::ReadWholeFile(cutscene.cut->physical, bytes)) {
            report.Error(cutscene.cut->path, "cannot be read");
        } else {
            CheckDefinition(std::string(bytes.begin(), bytes.end()), cutscene.cut->path, report);
        }
    }
    if (!cutscene.dat) {
        report.Warning("", "no " + name + ".dat: without camera paths the cutscene ends at once");
    }
    if (context.hasBase && !HasLibrary(context.index, name)) {
        report.Warning("", "no animation library anims/" + name + ": nothing moves",
                       "add the library, or leave the models without animation names");
    }
}

}  // namespace

size_t CheckCutsceneData(const CheckContext& context, const ValidationInput& input) {
    std::map<std::string, Cutscene> cutscenes;
    for (const vfs::FileEntry* entry : context.index.LooseFilesUnder(kDataDirectory)) {
        const std::string key = vfs::PathKey(entry->path);
        const std::string_view directory = vfs::ParentPath(key);
        // One asset directory selected: only a cutscene of that path.
        const bool selected = input.assetPath.empty() || vfs::PathKey(input.assetPath) == directory;
        if (!input.IsTarget(entry->layer) || vfs::ParentPath(directory) != kDataDirectory ||
            !selected) {
            continue;
        }
        const std::string name(vfs::LastSegment(directory));
        const std::string_view fileName = vfs::LastSegment(key);
        Cutscene& cutscene = cutscenes[name];
        if (fileName == name + ".cut") {
            cutscene.cut = entry;
        } else if (fileName == name + ".dat") {
            cutscene.dat = entry;
        } else {
            cutscene.others.push_back(entry);
        }
    }
    for (const auto& [name, cutscene] : cutscenes) {
        context.report.SetAsset(std::string(kDataDirectory) + "/" + name);
        CheckCutscene(context, name, cutscene);
    }
    return cutscenes.size();
}

void WarnIgnoredBreakables(const GlbCheck& glb, const std::vector<const cgltf_node*>& nodes) {
    for (const cgltf_node* node : nodes) {
        glb.Out().Warning(glb.Node(node),
                          "role breakable is ignored on a clump: the game breaks only models of "
                          "one atomic (format.md 9.2), and the node is neither a frame nor drawn",
                          "remove the node, or make the model an object");
    }
}

void CheckNamedClump(const GlbCheck& glb) {
    cutscene::ClumpPlan plan;
    std::string error;
    if (!cutscene::PlanClump(glb.Document(), plan, error)) {
        glb.Out().Error(glb.File(), "the loader rejects the clump: " + error,
                        "keep one root, frame names of at most 23 characters and a skin "
                        "whose joints visit the joint tree depth first");
        return;
    }
    WarnIgnoredBreakables(glb, plan.breakables);
    // Every atomic of a joint takes this form in a converted clump, the
    // vanilla cutscene models included, so the reading is a note (printed with
    // --verbose) rather than a warning.
    for (const cgltf_node* node : plan.boneMeshes) {
        glb.Out().Info(glb.Node(node),
                       "a mesh-only node below a joint is a mesh of the joint's frame, not a "
                       "frame of its own (format.md 5.3); give it extras.gtasa, even an empty "
                       "object, to make it a frame");
    }
    for (const cutscene::AtomicPlan& atomic : plan.atomics) {
        model::MeshData mesh;
        if (!model::AppendMesh(glb.Document(), atomic.node->mesh, atomic.bake, mesh, error)) {
            glb.Out().Error(glb.Node(atomic.node), "the loader rejects the mesh: " + error);
            continue;
        }
        model::WeldVertices(mesh);
        if (mesh.positions.size() > kMaxVertices) {
            glb.Out().Error(glb.Node(atomic.node), "more than 65535 vertices after welding");
        }
        std::vector<uint8_t> boneOfJoint;
        for (size_t j = 0; j < plan.inverseBinds.size(); ++j) {
            boneOfJoint.push_back(static_cast<uint8_t>(j));
        }
        std::vector<uint8_t> skin;
        if (atomic.skinned &&
            !ped::SkinStream(mesh, boneOfJoint, plan.inverseBinds, plan.inverseBindWords, skin,
                             error)) {
            glb.Out().Error(glb.Node(atomic.node), "the loader rejects the skin: " + error,
                            "limit the weights to 4 per vertex and export with skinning on");
        }
    }
}

}  // namespace validate
