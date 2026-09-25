#include "converter/formats/collision.h"

#include "converter/formats/collision_v2.h"

#include <cstring>
#include <utility>

namespace formats {

namespace {

// Entry header: FourCC, size of the rest of the entry, model name, model ID.
constexpr size_t kEntryPrefixSize = 8;
constexpr size_t kModelNameSize = 22;
constexpr size_t kLineSizeV1 = 24;

uint32_t VersionOf(const uint8_t* fourcc) {
    if (std::memcmp(fourcc, "COLL", 4) == 0) {
        return 1;
    }
    if (std::memcmp(fourcc, "COL", 3) == 0 && fourcc[3] >= '2' && fourcc[3] <= '4') {
        return static_cast<uint32_t>(fourcc[3] - '0');
    }
    return 0;
}

ColSurface ReadSurface(ByteReader& reader) {
    ColSurface surface;
    surface.material = reader.U8();
    surface.flag = reader.U8();
    surface.brightness = reader.U8();
    surface.light = reader.U8();
    return surface;
}

// Every COLL array is preceded by its count.
uint32_t ReadCount(ByteReader& reader, size_t itemSize) {
    const uint32_t count = reader.U32();
    return reader.HasItems(count, itemSize) ? count : 0;
}

void ReadSpheresV1(ByteReader& reader, ColModel& model) {
    model.spheres.resize(ReadCount(reader, 20));
    for (ColSphere& sphere : model.spheres) {
        sphere.radius = reader.F32();
        sphere.centre = reader.ReadVec3();
        sphere.surface = ReadSurface(reader);
    }
}

void ReadLinesV1(ByteReader& reader, ColModel& model) {
    model.lines.resize(ReadCount(reader, kLineSizeV1));
    for (ColLine& line : model.lines) {
        line.start = reader.ReadVec3();
        line.end = reader.ReadVec3();
    }
}

void ReadBoxesV1(ByteReader& reader, ColModel& model) {
    model.boxes.resize(ReadCount(reader, 28));
    for (ColBox& box : model.boxes) {
        box.min = reader.ReadVec3();
        box.max = reader.ReadVec3();
        box.surface = ReadSurface(reader);
    }
}

void ReadMeshV1(ByteReader& reader, ColModel& model) {
    model.vertices.resize(ReadCount(reader, 12));
    for (Vec3& vertex : model.vertices) {
        vertex = reader.ReadVec3();
    }
    model.faces.resize(ReadCount(reader, 16));
    for (ColFace& face : model.faces) {
        for (uint32_t& vertex : face.vertices) {
            vertex = reader.U32();
        }
        face.surface = ReadSurface(reader);
    }
    for (size_t i = 0; i < model.faces.size() && reader.Ok(); ++i) {
        for (uint32_t vertex : model.faces[i].vertices) {
            if (vertex >= model.vertices.size()) {
                reader.Fail(ParseFailure::Invalid, "face " + std::to_string(i) +
                                                       " uses missing vertex " +
                                                       std::to_string(vertex));
            }
        }
    }
}

ParseStatus ParseColBodyV1(ByteReader& reader, ColModel& model) {
    model.sphereRadius = reader.F32();
    model.sphereCentre = reader.ReadVec3();
    model.boundsMin = reader.ReadVec3();
    model.boundsMax = reader.ReadVec3();
    ReadSpheresV1(reader, model);
    ReadLinesV1(reader, model);
    ReadBoxesV1(reader, model);
    ReadMeshV1(reader, model);
    return reader.Finish("the COLL faces");
}

bool AllZero(ByteSpan span, size_t from) {
    for (size_t i = from; i < span.size; ++i) {
        if (span.data[i] != 0) {
            return false;
        }
    }
    return true;
}

}

ParseStatus ParseColModel(ByteSpan data, ColModel& model, size_t& entrySize) {
    ByteReader reader(data);
    const ByteSpan fourcc = reader.Take(4);
    const uint32_t size = reader.U32();
    model.name = reader.FixedString(kModelNameSize);
    model.modelId = reader.U16();
    if (!reader.Ok()) {
        return reader.Status();
    }
    model.version = VersionOf(fourcc.data);
    if (model.version == 0) {
        return InvalidStatus("unknown collision FourCC " +
                             std::string(reinterpret_cast<const char*>(fourcc.data), 4));
    }
    if (size > data.size - kEntryPrefixSize) {
        return ParseStatus{ParseFailure::Truncated,
                           model.name + ": entry of " + std::to_string(size) + " bytes, " +
                               std::to_string(data.size - kEntryPrefixSize) + " left"};
    }
    entrySize = kEntryPrefixSize + size;
    const ByteSpan entry{data.data, entrySize};
    ParseStatus status;
    if (model.version == 1) {
        ByteReader body(entry);
        body.Skip(kEntryPrefixSize + kModelNameSize + 2);
        status = ParseColBodyV1(body, model);
    } else {
        status = ParseColModelV2(entry, model);
    }
    if (!status.Ok()) {
        status.message = model.name + ": " + status.message;
    }
    return status;
}

bool StartsWithColFourCC(ByteSpan data) {
    return data.size >= 4 && VersionOf(data.data) != 0;
}

ParseStatus ParseHeaderlessColModel(ByteSpan body, ColModel& model) {
    model.version = 1;
    ByteReader reader(body);
    return ParseColBodyV1(reader, model);
}

ParseStatus ParseColFile(ByteSpan file, std::vector<ColModel>& models) {
    size_t offset = 0;
    while (file.size - offset >= kEntryPrefixSize && !AllZero({file.data + offset, 4}, 0)) {
        ColModel model;
        size_t entrySize = 0;
        const ParseStatus status =
            ParseColModel({file.data + offset, file.size - offset}, model, entrySize);
        if (!status.Ok()) {
            return ParseStatus{status.failure, "entry " + std::to_string(models.size()) + " (" +
                                                   status.message + ")"};
        }
        models.push_back(std::move(model));
        offset += entrySize;
    }
    if (!AllZero(file, offset)) {
        return ParseStatus{ParseFailure::Leftover, std::to_string(file.size - offset) +
                                                       " bytes after the last entry are not "
                                                       "zero padding"};
    }
    if (models.empty()) {
        return InvalidStatus("no collision entry");
    }
    return ParseStatus{};
}

}
