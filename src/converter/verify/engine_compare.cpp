#include "converter/verify/engine_compare.h"

#include "converter/ascii_text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <type_traits>

namespace verify {

namespace {

std::string FrameName(const EngineClump& clump, int frame) {
    return frame >= 0 && static_cast<size_t>(frame) < clump.frames.size()
               ? ToLowerAscii(clump.frames[static_cast<size_t>(frame)].name)
               : std::string("-");
}

// Joints pair by bone ID, which the engine finds them by (RpHAnimIDGetIndex);
// other frames by name, as the engine's frame searches compare names.
// The clump root pairs with the root: no frame search looks at its name.
std::string FrameKey(const EngineClump& clump, int frame) {
    const bool valid = frame >= 0 && static_cast<size_t>(frame) < clump.frames.size();
    const int bone = valid ? clump.frames[static_cast<size_t>(frame)].boneId : -1;
    if (valid && clump.frames[static_cast<size_t>(frame)].parent < 0) {
        return "(root)";
    }
    return bone >= 0 ? "bone " + std::to_string(bone) : FrameName(clump, frame);
}

std::string Joined(const std::vector<std::string>& names) {
    std::string text;
    for (const std::string& name : names) {
        text += (text.empty() ? "" : ", ") + name;
    }
    return "[" + text + "]";
}

template <typename T>
bool SameBits(const std::vector<T>& a, const std::vector<T>& b) {
    return a.size() == b.size() &&
           (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0);
}

// The first element whose bits differ, or the size when none does.
template <typename T>
size_t FirstDifference(const std::vector<T>& a, const std::vector<T>& b) {
    size_t i = 0;
    while (i < a.size() && i < b.size() && std::memcmp(&a[i], &b[i], sizeof(T)) == 0) {
        ++i;
    }
    return i;
}

std::string Floats(const float* values, size_t count) {
    std::string text;
    for (size_t i = 0; i < count; ++i) {
        char number[24];
        std::snprintf(number, sizeof(number), "%s%.9g", i ? " " : "",
                      static_cast<double>(values[i]));
        text += number;
    }
    return text;
}

class GeometryCompare {
public:
    GeometryCompare(const std::string& where, CompareReport& report)
        : where_(where), report_(report) {}

    void Run(const EngineGeometry& a, const EngineGeometry& b) {
        if (a.positions.size() != b.positions.size()) {
            Note("vertex count " + std::to_string(a.positions.size()) + " in the DFF, " +
                 std::to_string(b.positions.size()) + " in the loader");
            return;
        }
        Vectors("position", a.positions, b.positions);
        if (a.normals != b.normals) {
            Note(std::string("normals ") + (a.normals ? "only in the DFF" : "only in the loader"));
        } else {
            Vectors("normal", a.normalVectors, b.normalVectors);
        }
        if (a.texCoords.size() != b.texCoords.size()) {
            Note(std::to_string(a.texCoords.size()) + " UV sets in the DFF, " +
                 std::to_string(b.texCoords.size()) + " in the loader");
        }
        for (size_t set = 0; set < a.texCoords.size() && set < b.texCoords.size(); ++set) {
            Vectors("UV set " + std::to_string(set), a.texCoords[set], b.texCoords[set]);
        }
        Vectors("prelight", a.prelight, b.prelight);
        Vectors("night colour", a.night, b.night);
        Meshes(a, b);
        Materials(a.materials, b.materials);
        Skin(a, b);
    }

private:
    void Note(const std::string& text) { report_.differences.push_back(where_ + ": " + text); }

    template <typename T>
    void Vectors(const std::string& what, const std::vector<T>& a, const std::vector<T>& b) {
        if (SameBits(a, b)) {
            return;
        }
        if (a.size() != b.size()) {
            Note(what + ": " + std::to_string(a.size()) + " values in the DFF, " +
                 std::to_string(b.size()) + " in the loader");
            return;
        }
        size_t count = 0;
        for (size_t i = 0; i < a.size(); ++i) {
            count += std::memcmp(&a[i], &b[i], sizeof(T)) != 0 ? 1 : 0;
        }
        const size_t first = FirstDifference(a, b);
        std::string detail;
        if constexpr (std::is_same_v<typename T::value_type, float>) {
            detail = " (" + Floats(a[first].data(), a[first].size()) + " vs " +
                     Floats(b[first].data(), b[first].size()) + ")";
        }
        Note(what + " bits differ in " + std::to_string(count) + " of " +
             std::to_string(a.size()) + " vertices, first " + std::to_string(first) + detail);
    }

    // A texture the converter found in no dictionary of the model is left
    // out of the glb; RwTextureRead finds none for the DFF material either.
    void Materials(const std::vector<std::string>& a, const std::vector<std::string>& b) {
        bool missing = false;
        bool same = a.size() == b.size();
        for (size_t i = 0; same && i < a.size(); ++i) {
            missing = missing || (b[i].empty() && !a[i].empty());
            same = a[i] == b[i] || b[i].empty();
        }
        if (!same) {
            Note("material list " + Joined(a) + " in the DFF, " + Joined(b) + " in the loader");
        } else if (missing) {
            report_.explained.push_back(where_ + ": material list " + Joined(a) +
                                        " in the DFF names textures no dictionary holds");
        }
    }

    void Meshes(const EngineGeometry& a, const EngineGeometry& b) {
        if (a.strips != b.strips) {
            Note(std::string("meshes are ") + (a.strips ? "strips" : "lists") +
                 " in the DFF, " + (b.strips ? "strips" : "lists") + " in the loader");
        }
        if (a.meshes.size() != b.meshes.size()) {
            Note(std::to_string(a.meshes.size()) + " meshes in the DFF, " +
                 std::to_string(b.meshes.size()) + " in the loader");
            return;
        }
        for (size_t m = 0; m < a.meshes.size(); ++m) {
            const EngineMesh& left = a.meshes[m];
            const EngineMesh& right = b.meshes[m];
            if (left.material != right.material) {
                Note("mesh " + std::to_string(m) + " draws material " +
                     std::to_string(left.material) + " in the DFF, " +
                     std::to_string(right.material) + " in the loader");
            } else if (left.indices != right.indices) {
                Note("mesh " + std::to_string(m) + ": " + std::to_string(left.indices.size()) +
                     " indices in the DFF, " + std::to_string(right.indices.size()) +
                     " in the loader, first difference at " +
                     std::to_string(FirstDifference(left.indices, right.indices)));
            }
        }
    }

    void Skin(const EngineGeometry& a, const EngineGeometry& b) {
        if (a.skinned != b.skinned) {
            Note(std::string("skin ") + (a.skinned ? "only in the DFF" : "only in the loader"));
            return;
        }
        if (!a.skinned) {
            return;
        }
        const formats::Skin& x = a.skin;
        const formats::Skin& y = b.skin;
        if (x.boneCount != y.boneCount || x.maxWeights != y.maxWeights ||
            x.usedBones != y.usedBones) {
            Note("skin header: bones " + std::to_string(x.boneCount) + "/" +
                 std::to_string(y.boneCount) + ", most weights " + std::to_string(x.maxWeights) +
                 "/" + std::to_string(y.maxWeights) + ", used bones " +
                 std::to_string(x.usedBones.size()) + "/" + std::to_string(y.usedBones.size()));
        }
        Vectors("skin bone indices", x.indices, y.indices);
        Vectors("skin weights", x.weights, y.weights);
        if (!SameBits(x.inverseBindMatrices, y.inverseBindMatrices)) {
            Note("inverse bind matrices differ from matrix " +
                 std::to_string(FirstDifference(x.inverseBindMatrices, y.inverseBindMatrices)));
        }
    }

    std::string where_;
    CompareReport& report_;
};

std::vector<std::string> FrameKeys(const EngineClump& clump) {
    std::vector<std::string> names;
    for (size_t i = 0; i < clump.frames.size(); ++i) {
        names.push_back(FrameKey(clump, static_cast<int>(i)));
    }
    return names;
}

// Frames the engine keeps in the hierarchy: neither destroyed nor detached
// by the loader's account (EngineFrame).
bool Kept(const EngineClump& loader, const std::string& name) {
    for (size_t i = 0; i < loader.frames.size(); ++i) {
        if (FrameKey(loader, static_cast<int>(i)) == name) {
            return !loader.frames[i].destroyed && !loader.frames[i].detached;
        }
    }
    return true;
}

std::vector<std::string> KeptChildren(const EngineClump& clump, int parent,
                                      const EngineClump& loader) {
    std::vector<std::string> children;
    for (size_t k = 0; k < clump.frames.size(); ++k) {
        const std::string name = FrameKey(clump, static_cast<int>(k));
        if (clump.frames[k].parent == parent && Kept(loader, name)) {
            children.push_back(name);
        }
    }
    return children;
}

// RwFrameAddChild puts a frame first among its siblings, so the sibling order
// follows the frame order within a parent; across parents it leaves no trace.
void CompareChildren(const EngineClump& a, const EngineClump& b, CompareReport& report) {
    const std::vector<std::string> left = FrameKeys(a);
    const std::vector<std::string> right = FrameKeys(b);
    for (size_t i = 0; i < b.frames.size(); ++i) {
        const auto found = std::find(left.begin(), left.end(), right[i]);
        if (found == left.end() || b.frames[i].destroyed) {
            continue;
        }
        const std::vector<std::string> mine = KeptChildren(b, static_cast<int>(i), b);
        const std::vector<std::string> theirs =
            KeptChildren(a, static_cast<int>(found - left.begin()), b);
        if (mine != theirs) {
            report.differences.push_back("engine: children of " + right[i] + " " +
                                         Joined(theirs) + " in the DFF, " + Joined(mine) +
                                         " in the loader");
        }
    }
    for (const std::string& name : left) {
        if (std::find(right.begin(), right.end(), name) == right.end()) {
            report.differences.push_back("engine: frame " + name + " only in the DFF");
        }
    }
}

void CompareFrames(const EngineClump& a, const EngineClump& b, CompareReport& report) {
    CompareChildren(a, b, report);
    const std::vector<std::string> left = FrameKeys(a);
    const std::vector<std::string> right = FrameKeys(b);
    for (size_t i = 1; i < b.frames.size(); ++i) {
        // The first DFF frame of the same name, as the engine's searches find
        // it; the root's matrix comes from the entity, not the file.
        const auto found = std::find(left.begin(), left.end(), right[i]);
        const EngineFrame& y = b.frames[i];
        if (y.destroyed) {
            report.explained.push_back("engine: frame " + right[i] +
                                       ": the engine moves its atomic to the part frame and "
                                       "destroys it (CVehicleModelInfo::PreprocessHierarchy)");
            continue;
        }
        if (found == left.end()) {
            continue;
        }
        const EngineFrame& x = a.frames[static_cast<size_t>(found - left.begin())];
        if (ToLowerAscii(x.name) != ToLowerAscii(y.name)) {
            report.explained.push_back("engine: joint " + x.name + " is named " + y.name +
                                       ", the stock name of its bone ID");
        }
        if (!y.detached && FrameKey(a, x.parent) != FrameKey(b, y.parent)) {
            report.differences.push_back("engine: frame " + right[i] + " hangs from " +
                                         FrameKey(a, x.parent) + " in the DFF, " +
                                         FrameKey(b, y.parent) + " in the loader");
        }
        if (std::memcmp(x.matrix.data(), y.matrix.data(), sizeof(x.matrix)) != 0) {
            report.differences.push_back("engine: frame " + right[i] + " matrix " +
                                         Floats(x.matrix.data(), 12) + " in the DFF, " +
                                         Floats(y.matrix.data(), 12) + " in the loader");
        }
    }
}

// GetNameAndDamage reads a frame name ending in "_dam" as the damaged model.
bool IsDamaged(const EngineClump& clump, const EngineAtomic& atomic) {
    const std::string name = FrameName(clump, atomic.frame);
    return name.size() >= 4 && name.compare(name.size() - 4, 4, "_dam") == 0;
}

// Atomic models: the engine keeps the model's atomic and the damaged one by
// the frame name (CFileLoader::SetRelatedModelInfoCB), whatever their order.
void CompareAtomicModel(const EngineClump& a, const EngineClump& b, CompareReport& report) {
    for (const bool damaged : {false, true}) {
        const EngineAtomic* left = nullptr;
        const EngineAtomic* right = nullptr;
        for (const EngineAtomic& atomic : a.atomics) {
            left = !left && IsDamaged(a, atomic) == damaged ? &atomic : left;
        }
        for (const EngineAtomic& atomic : b.atomics) {
            right = !right && (atomic.frame == 1) == damaged ? &atomic : right;
        }
        const std::string where = damaged ? "engine: damaged atomic" : "engine: atomic";
        if (!left || !right) {
            if (left || right) {
                report.differences.push_back(where + (left ? " only in the DFF"
                                                           : " only in the loader"));
            }
            continue;
        }
        GeometryCompare(where, report).Run(left->geometry, right->geometry);
    }
}

}

void CompareEngineClumps(const EngineClump& reference, const EngineClump& converted,
                         LoaderLayout layout, CompareReport& report) {
    if (layout == LoaderLayout::kAtomicObject) {
        CompareAtomicModel(reference, converted, report);
        return;
    }
    CompareFrames(reference, converted, report);
    std::vector<std::string> left;
    std::vector<std::string> right;
    for (const EngineAtomic& atomic : reference.atomics) {
        left.push_back(FrameKey(reference, atomic.frame));
    }
    for (const EngineAtomic& atomic : converted.atomics) {
        right.push_back(FrameKey(converted, atomic.frame));
    }
    if (left.size() != right.size()) {
        report.differences.push_back("engine: atomics " + Joined(left) + " in the DFF, " +
                                     Joined(right) + " in the loader");
        return;
    }
    // Atomics pair in clump order; a vehicle mesh frame named by its role
    // (format.md 5.4) has another name than the DFF's.
    for (size_t i = 0; i < right.size(); ++i) {
        const std::string where = "engine: atomic " + std::to_string(i) + " on " + right[i];
        if (left[i] != right[i]) {
            const bool renamed = layout == LoaderLayout::kVehicle &&
                                 std::find(right.begin(), right.end(), left[i]) == right.end();
            (renamed ? report.explained : report.differences)
                .push_back(where + ", on " + left[i] + " in the DFF");
        }
        GeometryCompare(where, report)
            .Run(reference.atomics[i].geometry, converted.atomics[i].geometry);
    }
}

void CompareEngine(const convert::SourceModel& model, const std::filesystem::path& glbPath,
                   LoaderLayout layout, const std::string& modelName,
                   const std::string& vehicleType, CompareReport& report) {
    EngineClump converted;
    std::string error;
    if (!LoaderEngineClump(glbPath, layout, modelName, vehicleType, converted, error)) {
        report.differences.push_back("engine: the loader rejects the glb: " + error);
        return;
    }
    const size_t before = report.differences.size();
    CompareEngineClumps(DffEngineClump(model), converted, layout, report);
    report.summary.push_back("engine: " + std::to_string(converted.atomics.size()) +
                             " atomics, " + std::to_string(report.differences.size() - before) +
                             " differences");
}

}
