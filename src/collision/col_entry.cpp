#include "collision/col_entry.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace collision {
namespace {

constexpr size_t kEntryHeaderSize = 8;
constexpr size_t kNameSize = 22;
constexpr size_t kNameOffset = 8;
constexpr size_t kModelIdOffset = 30;
constexpr size_t kCol3HeaderSize = 120;
// Header fields after the flags: the sphere, box, line, vertex, face and
// plane offsets, then the COL3 shadow face count and shadow areas.
constexpr size_t kSpheresField = 84;
constexpr size_t kBoxesField = 88;
constexpr size_t kVerticesField = 96;
constexpr size_t kFacesField = 100;
constexpr size_t kShadowCountField = 108;
constexpr size_t kShadowVerticesField = 112;
constexpr size_t kShadowFacesField = 116;
// Area offsets count from the byte after the FourCC.
constexpr size_t kOffsetBase = 4;
constexpr uint32_t kFlagNotEmpty = 2;
constexpr uint32_t kFlagFaceGroups = 8;
constexpr uint32_t kFlagShadow = 16;
// Header counts of spheres, boxes and faces are 16-bit, and faces name
// their corners with 16-bit indices.
constexpr size_t kMaxCount = 0xFFFF;
constexpr size_t kMaxVertices = 0x10000;

class Writer {
public:
    void U8(uint8_t value) { bytes.push_back(value); }
    void U16(uint16_t value) { Raw(&value, sizeof(value)); }
    void I16(int16_t value) { Raw(&value, sizeof(value)); }
    void U32(uint32_t value) { Raw(&value, sizeof(value)); }
    void F32(float value) { Raw(&value, sizeof(value)); }
    void Vec3(const std::array<float, 3>& value) {
        for (const float component : value) {
            F32(component);
        }
    }
    void Raw(const void* data, size_t size) {
        const auto* begin = static_cast<const uint8_t*>(data);
        bytes.insert(bytes.end(), begin, begin + size);
    }
    void Align() {
        while (bytes.size() % 4 != 0) {
            U8(0);
        }
    }
    void PatchU32(size_t offset, uint32_t value) {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    }
    // The stored offset of the next area, or 0 for an empty one.
    uint32_t AreaOffset(bool empty) const {
        return empty ? 0 : static_cast<uint32_t>(bytes.size() - kOffsetBase);
    }

    std::vector<uint8_t> bytes;
};

void WriteSurface(Writer& out, const Surface& surface) {
    out.U8(surface.material);
    out.U8(surface.piece);
    out.U8(surface.lighting);
    out.U8(surface.light);
}

uint32_t WriteVertices(Writer& out, const FaceMesh& mesh) {
    const uint32_t offset = out.AreaOffset(mesh.vertices.empty());
    for (const std::array<int16_t, 3>& vertex : mesh.vertices) {
        for (const int16_t component : vertex) {
            out.I16(component);
        }
    }
    out.Align();
    return offset;
}

// The groups sit right before the faces with their count last; the loader
// finds them backwards from the face pointer (CCollisionData::GetFaceGroups).
void WriteFaceGroups(Writer& out, const std::vector<FaceGroup>& groups) {
    if (groups.empty()) {
        return;
    }
    for (const FaceGroup& group : groups) {
        out.Vec3(group.min);
        out.Vec3(group.max);
        out.U16(group.first);
        out.U16(group.last);
    }
    out.U32(static_cast<uint32_t>(groups.size()));
}

uint32_t WriteFaces(Writer& out, const FaceMesh& mesh) {
    const uint32_t offset = out.AreaOffset(mesh.faces.empty());
    for (const Face& face : mesh.faces) {
        for (const uint16_t corner : face.corners) {
            out.U16(corner);
        }
        out.U8(face.material);
        out.U8(face.lighting);
    }
    return offset;
}

}  // namespace

bool SplitArchive(const std::vector<uint8_t>& file, std::vector<Entry>& entries,
                  std::string& error) {
    size_t offset = 0;
    while (offset + kEntryHeaderSize <= file.size()) {
        const uint8_t* entry = file.data() + offset;
        if (std::all_of(entry, file.data() + file.size(), [](uint8_t b) { return b == 0; })) {
            return true;
        }
        if (std::memcmp(entry, "COL", 3) != 0) {
            error = "no COL entry at byte " + std::to_string(offset);
            return false;
        }
        uint32_t size = 0;
        std::memcpy(&size, entry + 4, sizeof(size));
        const size_t total = kEntryHeaderSize + size;
        if (total < kModelIdOffset + sizeof(uint16_t) || total > file.size() - offset) {
            error = "entry at byte " + std::to_string(offset) + " leaves the file";
            return false;
        }
        Entry parsed;
        const char* name = reinterpret_cast<const char*>(entry + kNameOffset);
        parsed.name.assign(name, strnlen(name, kNameSize));
        if (parsed.name.size() > kMaxEntryName) {
            error = "the entry at byte " + std::to_string(offset) + " has no name terminator";
            return false;
        }
        std::memcpy(&parsed.modelId, entry + kModelIdOffset, sizeof(parsed.modelId));
        parsed.bytes.assign(entry, entry + total);
        entries.push_back(std::move(parsed));
        offset += total;
    }
    if (offset != file.size()) {
        error = "the file ends inside an entry header";
        return false;
    }
    return true;
}

bool WriteCol3(const std::string& name, uint16_t modelId, const Model& model,
               std::vector<uint8_t>& bytes, std::string& error) {
    if (name.size() > kMaxEntryName) {
        error = "the name " + name + " is longer than the " + std::to_string(kMaxEntryName) +
                " characters a collision entry stores";
        return false;
    }
    const std::pair<const char*, size_t> counts[] = {
        {"spheres", model.spheres.size()},
        {"boxes", model.boxes.size()},
        {"faces", model.faces.faces.size()},
        {"shadow faces", model.shadow.faces.size()},
    };
    for (const auto& [what, count] : counts) {
        if (count > kMaxCount) {
            error = std::to_string(count) + " collision " + what + "; the game stores at most " +
                    std::to_string(kMaxCount);
            return false;
        }
    }
    for (const FaceMesh* mesh : {&model.faces, &model.shadow}) {
        if (mesh->vertices.size() > kMaxVertices) {
            error = std::to_string(mesh->vertices.size()) +
                    " collision vertices; faces name at most " + std::to_string(kMaxVertices);
            return false;
        }
    }
    Writer out;
    out.Raw("COL3", 4);
    out.U32(0);
    char stored[kNameSize] = {};
    std::memcpy(stored, name.data(), name.size());
    out.Raw(stored, sizeof(stored));
    out.U16(modelId);
    out.Vec3(model.boundsMin);
    out.Vec3(model.boundsMax);
    out.Vec3(model.sphereCentre);
    out.F32(model.sphereRadius);
    out.U16(static_cast<uint16_t>(model.spheres.size()));
    out.U16(static_cast<uint16_t>(model.boxes.size()));
    out.U16(static_cast<uint16_t>(model.faces.faces.size()));
    out.U8(0);
    out.U8(0);
    const bool notEmpty =
        !model.spheres.empty() || !model.boxes.empty() || !model.faces.faces.empty();
    out.U32((notEmpty ? kFlagNotEmpty : 0) | (model.groups.empty() ? 0 : kFlagFaceGroups) |
            (model.shadow.faces.empty() ? 0 : kFlagShadow));
    out.bytes.resize(kCol3HeaderSize);
    out.PatchU32(kShadowCountField, static_cast<uint32_t>(model.shadow.faces.size()));

    out.PatchU32(kSpheresField, out.AreaOffset(model.spheres.empty()));
    for (const Sphere& sphere : model.spheres) {
        out.Vec3(sphere.centre);
        out.F32(sphere.radius);
        WriteSurface(out, sphere.surface);
    }
    out.PatchU32(kBoxesField, out.AreaOffset(model.boxes.empty()));
    for (const Box& box : model.boxes) {
        out.Vec3(box.min);
        out.Vec3(box.max);
        WriteSurface(out, box.surface);
    }
    out.PatchU32(kVerticesField, WriteVertices(out, model.faces));
    WriteFaceGroups(out, model.groups);
    out.PatchU32(kFacesField, WriteFaces(out, model.faces));
    out.PatchU32(kShadowVerticesField, WriteVertices(out, model.shadow));
    out.PatchU32(kShadowFacesField, WriteFaces(out, model.shadow));
    out.Align();
    out.PatchU32(4, static_cast<uint32_t>(out.bytes.size() - kEntryHeaderSize));
    bytes = std::move(out.bytes);
    return true;
}

}  // namespace collision
