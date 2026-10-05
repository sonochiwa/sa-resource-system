#include "converter/verify/engine_geometry.h"

#include "converter/convert/skin_data.h"

#include <cstdio>
#include <cstring>
#include <type_traits>

namespace verify {

namespace {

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

std::string UsedBones(const std::vector<uint8_t>& bones) {
    std::vector<std::string> names;
    for (const uint8_t bone : bones) {
        names.push_back(std::to_string(bone));
    }
    return JoinedNames(names);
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
            detail = " (" + FloatText(a[first].data(), a[first].size()) + " vs " +
                     FloatText(b[first].data(), b[first].size()) + ")";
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
            Note("material list " + JoinedNames(a) + " in the DFF, " + JoinedNames(b) +
                 " in the loader");
        } else if (missing) {
            report_.explained.push_back(where_ + ": material list " + JoinedNames(a) +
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

    // glTF holds one weight per joint and vertex, so a vertex that lists a
    // bone twice in the DFF keeps the sum of the two (format.md 6.3).
    void Influences(const formats::Skin& x, const formats::Skin& y) {
        if (SameBits(x.indices, y.indices) && SameBits(x.weights, y.weights)) {
            return;
        }
        formats::Skin merged = x;
        const size_t vertices = convert::MergeRepeatedBones(merged);
        if (vertices > 0 && SameBits(merged.indices, y.indices) &&
            SameBits(merged.weights, y.weights)) {
            report_.explained.push_back(
                where_ + ": " + std::to_string(vertices) +
                " vertices list a bone twice; the loader has the sum of its weights, which skins "
                "the vertex alike up to float rounding (format.md 6.3)");
            return;
        }
        Vectors("skin bone indices", x.indices, y.indices);
        Vectors("skin weights", x.weights, y.weights);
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
                 "/" + std::to_string(y.maxWeights) + ", used bones " + UsedBones(x.usedBones) +
                 " in the DFF, " + UsedBones(y.usedBones) + " in the loader");
        }
        Influences(x, y);
        if (!SameBits(x.inverseBindMatrices, y.inverseBindMatrices)) {
            Note("inverse bind matrices differ from matrix " +
                 std::to_string(FirstDifference(x.inverseBindMatrices, y.inverseBindMatrices)));
        }
    }

    std::string where_;
    CompareReport& report_;
};

}

void CompareEngineGeometry(const std::string& where, const EngineGeometry& reference,
                           const EngineGeometry& converted, CompareReport& report) {
    GeometryCompare(where, report).Run(reference, converted);
}

std::string JoinedNames(const std::vector<std::string>& names) {
    std::string text;
    for (const std::string& name : names) {
        text += (text.empty() ? "" : ", ") + name;
    }
    return "[" + text + "]";
}

std::string FloatText(const float* values, size_t count) {
    std::string text;
    for (size_t i = 0; i < count; ++i) {
        char number[24];
        std::snprintf(number, sizeof(number), "%s%.9g", i ? " " : "",
                      static_cast<double>(values[i]));
        text += number;
    }
    return text;
}

}
