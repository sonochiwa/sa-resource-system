#include "vehicle/part_collector.h"

#include "core/log.h"

namespace vehicle {
namespace {

constexpr int kMaxDepth = 64;
constexpr int kFormatVersion = 1;

struct Context {
    int part;
    std::string state;
    std::string lod;
};

class Collector {
public:
    Collector(const model::GltfDocument& document, PartSet& set) : document_(document), set_(set) {}

    bool Run(std::string& error) {
        if (!FindRoot(error)) {
            return false;
        }
        const cgltf_data& data = document_.data();
        const model::Mat4 toRoot = model::InverseAffine(document_.World(set_.root));
        set_.nodeTransforms.resize(data.nodes_count);
        for (cgltf_size i = 0; i < data.nodes_count; ++i) {
            set_.nodeTransforms[i] =
                model::GltfToGta(model::Multiply(toRoot, document_.World(&data.nodes[i])));
        }
        for (cgltf_size i = 0; i < set_.root->children_count; ++i) {
            if (!Visit(set_.root->children[i], Context{-1, "", ""}, 1, error)) {
                return false;
            }
        }
        if (set_.root->mesh) {
            core::Log("the root node's mesh is ignored");
        }
        return true;
    }

private:
    bool FindRoot(std::string& error) {
        const cgltf_data& data = document_.data();
        for (cgltf_size i = 0; i < data.nodes_count; ++i) {
            if (document_.Node(&data.nodes[i]).role != "root") {
                continue;
            }
            if (set_.root) {
                error = "more than one node has role root";
                return false;
            }
            set_.root = &data.nodes[i];
        }
        if (!set_.root) {
            error = "no node has role root";
            return false;
        }
        if (document_.Node(set_.root).formatVersion != kFormatVersion) {
            error = "the root node's formatVersion is not 1";
            return false;
        }
        return true;
    }

    // The part a role node belongs to, created on first sight.
    bool RolePart(const cgltf_node* node, int enclosing, int& index, std::string& error) {
        const model::NodeExtras& extras = document_.Node(node);
        Part part;
        part.parentPart = enclosing;
        if (extras.role == "dummy") {
            part.kind = PartKind::kDummy;
            part.key = "dummy:" + extras.dummy;
            if (!DummyFrameName(extras.dummy, part.frameName)) {
                error = "unknown dummy " + extras.dummy;
                return false;
            }
        } else if (extras.role == "upgradeMount") {
            part.kind = PartKind::kUpgrade;
            const bool damaged = extras.state == "damaged";
            part.key = "upgrade:" + extras.upgradeSlot + (damaged ? ":dam" : "");
            if (!UpgradeFrameName(extras.upgradeSlot, damaged, part.frameName)) {
                error = "unknown upgrade slot " + extras.upgradeSlot;
                return false;
            }
        } else if (extras.role == "extra") {
            part.kind = PartKind::kExtra;
            part.extraIndex = extras.index;
            part.key = "extra:" + std::to_string(extras.index);
            part.frameName = "extra" + std::to_string(extras.index);
            if (extras.index < 1 || extras.index > 6) {
                error = "extra index outside 1-6";
                return false;
            }
        } else {
            part.key = extras.role + ":" + extras.side + ":" + std::to_string(extras.index) +
                       ":" + extras.motion;
            if (!AutomobilePart(extras.role, extras.side, extras.index, part.name)) {
                error = "role " + extras.role + " " + extras.side + " " +
                        std::to_string(extras.index) + " is not in the automobile table";
                return false;
            }
            part.frameName = part.name.pivot;
        }
        for (size_t i = 0; i < set_.parts.size(); ++i) {
            if (set_.parts[i].key == part.key) {
                index = static_cast<int>(i);
                return true;
            }
        }
        set_.parts.push_back(std::move(part));
        index = static_cast<int>(set_.parts.size() - 1);
        return true;
    }

    int LoosePart(const cgltf_node* node, int enclosing) {
        Part part;
        part.kind = PartKind::kLoose;
        part.parentPart = enclosing;
        part.key = "node:" + std::to_string(cgltf_node_index(&document_.data(), node));
        part.frameName = LooseFrameName(node->name, cgltf_node_index(&document_.data(), node));
        part.roleNodes.push_back(node);
        set_.parts.push_back(std::move(part));
        return static_cast<int>(set_.parts.size() - 1);
    }

    bool Skipped(const cgltf_node* node, const model::NodeExtras& extras) {
        if (extras.collision) {
            return true;
        }
        if (extras.effect || node->light) {
            core::Log("node %s: 2dfx effects are not loaded yet", node->name ? node->name : "");
            return true;
        }
        return false;
    }

    bool Visit(const cgltf_node* node, Context context, int depth, std::string& error) {
        const model::NodeExtras& extras = document_.Node(node);
        if (depth > kMaxDepth || Skipped(node, extras)) {
            return true;
        }
        if (extras.role == "root") {
            error = "a root node below the root";
            return false;
        }
        if (!extras.state.empty()) {
            context.state = extras.state;
        }
        if (!extras.lod.empty()) {
            context.lod = extras.lod;
        }
        if (!extras.role.empty()) {
            int part = -1;
            if (!RolePart(node, context.part, part, error)) {
                return false;
            }
            set_.parts[static_cast<size_t>(part)].roleNodes.push_back(node);
            context = Context{part, extras.state, extras.lod};
        } else if (context.part < 0 && (node->mesh || extras.present)) {
            context = Context{LoosePart(node, -1), extras.state, extras.lod};
        }
        if (node->mesh && context.part >= 0) {
            set_.parts[static_cast<size_t>(context.part)]
                .members[MemberKey(context.state, context.lod)]
                .push_back(node);
        }
        for (cgltf_size i = 0; i < node->children_count; ++i) {
            if (!Visit(node->children[i], context, depth + 1, error)) {
                return false;
            }
        }
        return true;
    }

    const model::GltfDocument& document_;
    PartSet& set_;
};

}  // namespace

bool CollectParts(const model::GltfDocument& document, PartSet& set, std::string& error) {
    Collector collector(document, set);
    return collector.Run(error);
}

std::string MemberKey(const std::string& state, const std::string& lod) {
    return state + "|" + lod;
}

}  // namespace vehicle
