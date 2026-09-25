#include "converter/formats/collision_v2.h"

#include <algorithm>
#include <string>
#include <vector>

namespace formats {

namespace {

constexpr size_t kFileHeaderSize = 32;
// Offsets in the header count from the byte after the FourCC.
constexpr size_t kOffsetBase = 4;
constexpr size_t kSphereSize = 20;
constexpr size_t kBoxSize = 28;
constexpr size_t kLineSize = 32;
constexpr size_t kVertexSize = 6;
constexpr size_t kFaceSize = 8;
constexpr size_t kFaceGroupSize = 28;
// Areas start on four-byte boundaries; fewer bytes than this between them are alignment.
constexpr size_t kMaxAlignment = 3;
constexpr float kVertexScale = 1.0f / 128.0f;

constexpr uint32_t kFlagFaceGroups = 8;

struct HeaderV2 {
    uint16_t spheres = 0;
    uint16_t boxes = 0;
    uint16_t faces = 0;
    uint8_t lines = 0;
    uint32_t sphereOffset = 0;
    uint32_t boxOffset = 0;
    uint32_t lineOffset = 0;
    uint32_t vertexOffset = 0;
    uint32_t faceOffset = 0;
    uint32_t shadowFaces = 0;
    uint32_t shadowVertexOffset = 0;
    uint32_t shadowFaceOffset = 0;
};

enum class AreaKind {
    Spheres,
    Boxes,
    Lines,
    Vertices,
    FaceGroups,
    Faces,
    ShadowVertices,
    ShadowFaces,
};

// A data area in absolute entry offsets. Vertex areas have no stored count
// and extend to the next area.
struct Area {
    AreaKind kind = AreaKind::Spheres;
    size_t begin = 0;
    size_t end = 0;
    bool openEnded = false;
};

HeaderV2 ReadHeader(ByteReader& reader, ColModel& model) {
    HeaderV2 header;
    reader.Skip(kFileHeaderSize);
    model.boundsMin = reader.ReadVec3();
    model.boundsMax = reader.ReadVec3();
    model.sphereCentre = reader.ReadVec3();
    model.sphereRadius = reader.F32();
    header.spheres = reader.U16();
    header.boxes = reader.U16();
    header.faces = reader.U16();
    header.lines = reader.U8();
    reader.Skip(1);
    model.flags = reader.U32();
    header.sphereOffset = reader.U32();
    header.boxOffset = reader.U32();
    header.lineOffset = reader.U32();
    header.vertexOffset = reader.U32();
    header.faceOffset = reader.U32();
    model.planesOffset = reader.U32();
    if (model.version >= 3) {
        header.shadowFaces = reader.U32();
        header.shadowVertexOffset = reader.U32();
        header.shadowFaceOffset = reader.U32();
    }
    if (model.version >= 4) {
        model.col4Extra = reader.U32();
    }
    return header;
}

const char* AreaName(AreaKind kind) {
    switch (kind) {
    case AreaKind::Spheres:
        return "spheres";
    case AreaKind::Boxes:
        return "boxes";
    case AreaKind::Lines:
        return "lines";
    case AreaKind::Vertices:
        return "vertices";
    case AreaKind::FaceGroups:
        return "face groups";
    case AreaKind::Faces:
        return "faces";
    case AreaKind::ShadowVertices:
        return "shadow vertices";
    case AreaKind::ShadowFaces:
        return "shadow faces";
    }
    return "";
}

void AddArea(std::vector<Area>& areas, ByteReader& reader, AreaKind kind, uint32_t offset,
             uint64_t count, size_t itemSize) {
    if (offset == 0) {
        if (count != 0) {
            reader.Fail(ParseFailure::Invalid, std::to_string(count) + " " + AreaName(kind) +
                                                   " without an offset");
        }
        return;
    }
    Area area;
    area.kind = kind;
    area.begin = offset + kOffsetBase;
    area.end = area.begin + static_cast<size_t>(count * itemSize);
    area.openEnded = itemSize == 0;
    areas.push_back(area);
}

// The face group count is stored just before the faces, the groups before it.
void AddFaceGroups(std::vector<Area>& areas, ByteReader& reader, ByteSpan entry,
                   const HeaderV2& header, const ColModel& model) {
    if ((model.flags & kFlagFaceGroups) == 0 || header.faceOffset == 0) {
        return;
    }
    const size_t countOffset = header.faceOffset + kOffsetBase - 4;
    ByteReader countReader(entry);
    countReader.Skip(countOffset);
    const uint32_t groups = countReader.U32();
    if (!countReader.Ok() || static_cast<uint64_t>(groups) * kFaceGroupSize > countOffset) {
        reader.Fail(ParseFailure::Invalid, "face group count " + std::to_string(groups) +
                                               " does not fit before the faces");
        return;
    }
    Area area;
    area.kind = AreaKind::FaceGroups;
    area.begin = countOffset - groups * kFaceGroupSize;
    area.end = countOffset + 4;
    areas.push_back(area);
}

// Sorts the areas and checks that they tile the data after the header, with
// at most alignment bytes between them. Open-ended areas are closed here.
void LayOutAreas(std::vector<Area>& areas, ByteReader& reader, size_t dataBegin, size_t dataEnd,
                 ColModel& model) {
    std::stable_sort(areas.begin(), areas.end(),
                     [](const Area& a, const Area& b) { return a.begin < b.begin; });
    size_t cursor = dataBegin;
    for (size_t i = 0; i < areas.size() && reader.Ok(); ++i) {
        Area& area = areas[i];
        if (area.openEnded) {
            area.end = i + 1 < areas.size() ? areas[i + 1].begin : dataEnd;
            area.end = std::max(area.end, area.begin);
            const size_t tail = (area.end - area.begin) % kVertexSize;
            area.end -= tail <= kMaxAlignment ? tail : 0;
        }
        if (area.begin < cursor || area.end > dataEnd) {
            reader.Fail(area.end > dataEnd ? ParseFailure::Truncated : ParseFailure::Invalid,
                        std::string(AreaName(area.kind)) + " at offset " +
                            std::to_string(area.begin) + " overlap or leave the entry");
            return;
        }
        if (area.begin - cursor > kMaxAlignment) {
            reader.Fail(ParseFailure::Leftover, std::to_string(area.begin - cursor) +
                                                    " unused bytes before the " +
                                                    AreaName(area.kind));
            return;
        }
        model.paddingBytes += area.begin - cursor;
        cursor = area.end;
    }
    if (reader.Ok() && dataEnd - cursor > kMaxAlignment) {
        reader.Fail(ParseFailure::Leftover,
                    std::to_string(dataEnd - cursor) + " unused bytes after the last area");
    }
    model.paddingBytes += reader.Ok() ? dataEnd - cursor : 0;
}

ColSurface ReadFaceSurface(ByteReader& reader) {
    ColSurface surface;
    surface.material = reader.U8();
    surface.light = reader.U8();
    return surface;
}

void ReadVertices(ByteReader& reader, size_t count, std::vector<Vec3>& vertices) {
    vertices.resize(count);
    for (Vec3& vertex : vertices) {
        vertex.x = reader.I16() * kVertexScale;
        vertex.y = reader.I16() * kVertexScale;
        vertex.z = reader.I16() * kVertexScale;
    }
}

void ReadFaces(ByteReader& reader, size_t count, std::vector<ColFace>& faces) {
    faces.resize(count);
    for (ColFace& face : faces) {
        for (uint32_t& vertex : face.vertices) {
            vertex = reader.U16();
        }
        face.surface = ReadFaceSurface(reader);
    }
}

void ReadSpheres(ByteReader& reader, size_t count, ColModel& model) {
    model.spheres.resize(count);
    for (ColSphere& sphere : model.spheres) {
        sphere.centre = reader.ReadVec3();
        sphere.radius = reader.F32();
        sphere.surface.material = reader.U8();
        sphere.surface.flag = reader.U8();
        sphere.surface.brightness = reader.U8();
        sphere.surface.light = reader.U8();
    }
}

void ReadBoxes(ByteReader& reader, size_t count, ColModel& model) {
    model.boxes.resize(count);
    for (ColBox& box : model.boxes) {
        box.min = reader.ReadVec3();
        box.max = reader.ReadVec3();
        box.surface.material = reader.U8();
        box.surface.flag = reader.U8();
        box.surface.brightness = reader.U8();
        box.surface.light = reader.U8();
    }
}

void ReadLines(ByteReader& reader, size_t count, ColModel& model) {
    model.lines.resize(count);
    for (ColLine& line : model.lines) {
        line.start = reader.ReadVec3();
        reader.Skip(4);
        line.end = reader.ReadVec3();
        reader.Skip(4);
    }
}

void ReadFaceGroups(ByteReader& reader, size_t count, ColModel& model) {
    model.faceGroups.resize(count);
    for (ColFaceGroup& group : model.faceGroups) {
        group.min = reader.ReadVec3();
        group.max = reader.ReadVec3();
        group.first = reader.U16();
        group.last = reader.U16();
    }
    reader.Skip(4);
}

void ReadArea(const Area& area, ByteSpan entry, ColModel& model, ByteReader& status) {
    ByteReader reader(ByteSpan{entry.data + area.begin, area.end - area.begin});
    const size_t size = area.end - area.begin;
    switch (area.kind) {
    case AreaKind::Spheres:
        ReadSpheres(reader, size / kSphereSize, model);
        break;
    case AreaKind::Boxes:
        ReadBoxes(reader, size / kBoxSize, model);
        break;
    case AreaKind::Lines:
        ReadLines(reader, size / kLineSize, model);
        break;
    case AreaKind::Vertices:
        ReadVertices(reader, size / kVertexSize, model.vertices);
        break;
    case AreaKind::FaceGroups:
        ReadFaceGroups(reader, (size - 4) / kFaceGroupSize, model);
        break;
    case AreaKind::Faces:
        ReadFaces(reader, size / kFaceSize, model.faces);
        break;
    case AreaKind::ShadowVertices:
        ReadVertices(reader, size / kVertexSize, model.shadowVertices);
        break;
    case AreaKind::ShadowFaces:
        ReadFaces(reader, size / kFaceSize, model.shadowFaces);
        break;
    }
    const ParseStatus result = reader.Finish(AreaName(area.kind));
    if (!result.Ok()) {
        status.Fail(result.failure, result.message);
    }
}

void CheckFaces(ByteReader& reader, const std::vector<ColFace>& faces, size_t vertices,
                const char* what) {
    for (size_t i = 0; i < faces.size() && reader.Ok(); ++i) {
        for (uint32_t vertex : faces[i].vertices) {
            if (vertex >= vertices) {
                reader.Fail(ParseFailure::Invalid, std::string(what) + " " + std::to_string(i) +
                                                       " uses vertex " + std::to_string(vertex) +
                                                       " of " + std::to_string(vertices));
            }
        }
    }
}

void CheckFaceGroups(ByteReader& reader, const ColModel& model) {
    for (size_t i = 0; i < model.faceGroups.size() && reader.Ok(); ++i) {
        const ColFaceGroup& group = model.faceGroups[i];
        if (group.first > group.last || group.last >= model.faces.size()) {
            reader.Fail(ParseFailure::Invalid, "face group " + std::to_string(i) + " spans " +
                                                   std::to_string(group.first) + ".." +
                                                   std::to_string(group.last) + " of " +
                                                   std::to_string(model.faces.size()) + " faces");
        }
    }
}

}

ParseStatus ParseColModelV2(ByteSpan entry, ColModel& model) {
    ByteReader reader(entry);
    const HeaderV2 header = ReadHeader(reader, model);
    if (!reader.Ok()) {
        return reader.Status();
    }
    std::vector<Area> areas;
    AddArea(areas, reader, AreaKind::Spheres, header.sphereOffset, header.spheres, kSphereSize);
    AddArea(areas, reader, AreaKind::Boxes, header.boxOffset, header.boxes, kBoxSize);
    AddArea(areas, reader, AreaKind::Lines, header.lineOffset, header.lines, kLineSize);
    AddArea(areas, reader, AreaKind::Vertices, header.vertexOffset, 0, 0);
    AddArea(areas, reader, AreaKind::Faces, header.faceOffset, header.faces, kFaceSize);
    AddArea(areas, reader, AreaKind::ShadowVertices, header.shadowVertexOffset, 0, 0);
    AddArea(areas, reader, AreaKind::ShadowFaces, header.shadowFaceOffset, header.shadowFaces,
            kFaceSize);
    AddFaceGroups(areas, reader, entry, header, model);
    LayOutAreas(areas, reader, reader.Offset(), entry.size, model);
    for (size_t i = 0; i < areas.size() && reader.Ok(); ++i) {
        ReadArea(areas[i], entry, model, reader);
    }
    CheckFaces(reader, model.faces, model.vertices.size(), "face");
    CheckFaces(reader, model.shadowFaces, model.shadowVertices.size(), "shadow face");
    CheckFaceGroups(reader, model);
    return reader.Status();
}

}
