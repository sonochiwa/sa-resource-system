#include "converter/collision_validation.h"

#include "converter/ascii_text.h"
#include "converter/formats/collision.h"

#include <algorithm>
#include <array>
#include <vector>

namespace {

constexpr uint32_t kFlagNotEmpty = 2;
constexpr uint32_t kFlagFaceGroups = 8;
constexpr uint32_t kFlagShadowMesh = 16;
// Half a step of the COL2 fixed-point vertex format.
constexpr float kBoundsTolerance = 1.0f / 256.0f;

// Occurrences of each value of a byte field.
using ByteCounts = std::array<uint64_t, 256>;

void TallyBytes(FormatStats& stats, ParserId id, const char* key,
                   const ByteCounts& counts) {
    for (size_t material = 0; material < counts.size(); ++material) {
        if (counts[material] != 0) {
            stats.Tally(id, key, std::to_string(material), counts[material]);
        }
    }
}

bool Inside(const formats::Vec3& point, const formats::ColModel& model) {
    return point.x >= model.boundsMin.x - kBoundsTolerance &&
           point.y >= model.boundsMin.y - kBoundsTolerance &&
           point.z >= model.boundsMin.z - kBoundsTolerance &&
           point.x <= model.boundsMax.x + kBoundsTolerance &&
           point.y <= model.boundsMax.y + kBoundsTolerance &&
           point.z <= model.boundsMax.z + kBoundsTolerance;
}

// Highest vertex index the faces use, plus one.
size_t UsedVertices(const std::vector<formats::ColFace>& faces) {
    size_t used = 0;
    for (const formats::ColFace& face : faces) {
        for (uint32_t vertex : face.vertices) {
            used = std::max<size_t>(used, vertex + size_t{1});
        }
    }
    return used;
}

void CheckFaces(FormatStats& stats, ParserId id, const formats::ColModel& model) {
    ByteCounts materials{};
    ByteCounts day{};
    ByteCounts night{};
    ByteCounts brightness{};
    for (const formats::ColFace& face : model.faces) {
        ++materials[face.surface.material];
        ++day[face.surface.light & 0x0F];
        ++night[face.surface.light >> 4];
        ++brightness[face.surface.brightness];
    }
    TallyBytes(stats, id, "face surface material", materials);
    TallyBytes(stats, id, "face light day (low nibble)", day);
    TallyBytes(stats, id, "face light night (high nibble)", night);
    if (model.version == 1) {
        TallyBytes(stats, id, "COLL face brightness byte", brightness);
    }
    materials.fill(0);
    day.fill(0);
    night.fill(0);
    for (const formats::ColFace& face : model.shadowFaces) {
        ++materials[face.surface.material];
        ++day[face.surface.light & 0x0F];
        ++night[face.surface.light >> 4];
    }
    TallyBytes(stats, id, "shadow face surface material", materials);
    TallyBytes(stats, id, "shadow face light day (low nibble)", day);
    TallyBytes(stats, id, "shadow face light night (high nibble)", night);
    stats.Range(id, "unused vertex slots",
                static_cast<double>(model.vertices.size() - UsedVertices(model.faces)));
    stats.Range(id, "unused shadow vertex slots",
                static_cast<double>(model.shadowVertices.size() -
                                    UsedVertices(model.shadowFaces)));
    bool inside = true;
    for (const formats::Vec3& vertex : model.vertices) {
        inside = inside && Inside(vertex, model);
    }
    stats.Tally(id, "vertices inside the bounding box", YesNo(inside));
    if (!inside) {
        stats.Tally(id, "entries with vertices outside their bounding box", model.name);
    }
}

void CheckVolumes(FormatStats& stats, ParserId id, const formats::ColModel& model) {
    ByteCounts sphereSurfaces{};
    ByteCounts boxSurfaces{};
    ByteCounts light{};
    for (const formats::ColSphere& sphere : model.spheres) {
        ++sphereSurfaces[sphere.surface.material];
        ++light[sphere.surface.light];
        stats.Tally(id, "sphere piece", std::to_string(sphere.surface.flag));
        stats.Range(id, "sphere radius", sphere.radius);
    }
    for (const formats::ColBox& box : model.boxes) {
        ++boxSurfaces[box.surface.material];
        ++light[box.surface.light];
        stats.Tally(id, "box piece", std::to_string(box.surface.flag));
    }
    TallyBytes(stats, id, "sphere surface material", sphereSurfaces);
    TallyBytes(stats, id, "box surface material", boxSurfaces);
    TallyBytes(stats, id, "sphere and box light byte", light);
}

void CheckFaceGroups(FormatStats& stats, ParserId id, const formats::ColModel& model) {
    if (model.faceGroups.empty()) {
        return;
    }
    // Whether the groups split the face list into consecutive runs.
    size_t next = 0;
    bool contiguous = true;
    for (const formats::ColFaceGroup& group : model.faceGroups) {
        contiguous = contiguous && group.first == next;
        next = group.last + size_t{1};
    }
    contiguous = contiguous && next == model.faces.size();
    stats.Tally(id, "face groups cover all faces in order", YesNo(contiguous));
}

void CheckModel(FormatStats& stats, ParserId id, const formats::ColModel& model) {
    static const char* const kVersions[] = {"", "COLL", "COL2", "COL3", "COL4"};
    stats.Tally(id, "version", kVersions[model.version]);
    stats.Range(id, "spheres", static_cast<double>(model.spheres.size()));
    stats.Range(id, "boxes", static_cast<double>(model.boxes.size()));
    stats.Range(id, "lines", static_cast<double>(model.lines.size()));
    stats.Range(id, "vertices", static_cast<double>(model.vertices.size()));
    stats.Range(id, "faces", static_cast<double>(model.faces.size()));
    stats.Range(id, "face groups", static_cast<double>(model.faceGroups.size()));
    stats.Range(id, "shadow vertices", static_cast<double>(model.shadowVertices.size()));
    stats.Range(id, "shadow faces", static_cast<double>(model.shadowFaces.size()));
    stats.Tally(id, "has shadow mesh", YesNo(!model.shadowFaces.empty()));
    stats.Tally(id, "has lines", YesNo(!model.lines.empty()));
    stats.Tally(id, "model ID", model.modelId == 0      ? "0"
                                : model.modelId == 0xFFFF ? "0xFFFF"
                                                          : "other");
    if (model.version >= 2) {
        stats.Tally(id, "flags", FormatHex(model.flags, 2));
        const bool hasData = !model.spheres.empty() || !model.boxes.empty() ||
                             !model.faces.empty();
        stats.Tally(id, "not-empty flag matches the data",
                    YesNo(((model.flags & kFlagNotEmpty) != 0) == hasData));
        stats.Tally(id, "face group flag matches the data",
                    YesNo(((model.flags & kFlagFaceGroups) != 0) == !model.faceGroups.empty()));
        stats.Tally(id, "shadow flag matches the data",
                    YesNo(((model.flags & kFlagShadowMesh) != 0) == !model.shadowFaces.empty()));
        stats.Tally(id, "triangle plane offset set", YesNo(model.planesOffset != 0));
        stats.Range(id, "alignment bytes", static_cast<double>(model.paddingBytes));
    }
    if (model.version == 4) {
        stats.Tally(id, "COL4 extra field", FormatHex(model.col4Extra, 1));
    }
    CheckVolumes(stats, id, model);
    CheckFaces(stats, id, model);
    CheckFaceGroups(stats, id, model);
}

// The game reads its version text from models/coll/peds.col (ValidateVersion,
// 0x5BA0BC): every 100th byte from offset 100, minus 23, up to a NUL. It never
// loads that file as collision, and the stamp overwrites bytes of its entries.
constexpr const char* kVersionStampFile = "models/coll/peds.col";
constexpr size_t kStampStep = 100;
constexpr uint8_t kStampBias = 23;
constexpr size_t kStampMaxLength = 128;
constexpr size_t kEntryPrefixBytes = 8;

// Returns the stamp text; stampEnd receives the offset after its last byte.
std::string ReadVersionStamp(formats::ByteSpan data, size_t& stampEnd) {
    std::string text;
    stampEnd = 0;
    for (size_t i = 1; i <= kStampMaxLength && kStampStep * i < data.size; ++i) {
        const size_t offset = kStampStep * i;
        stampEnd = offset + 1;
        const char c = static_cast<char>(data.data[offset] - kStampBias);
        if (c == '\0') {
            break;
        }
        text.push_back(c);
    }
    return text;
}

// Several peds.col entries are one byte shorter than their size field says:
// their model name field has 21 bytes instead of 22, so the bounds start at
// byte 31 and the next entry one byte early.
constexpr size_t kShortHeaderBytes = 31;

bool ColFourCCAt(formats::ByteSpan data, size_t offset) {
    return offset < data.size &&
           formats::StartsWithColFourCC({data.data + offset, data.size - offset});
}

// Checks the peds.col entry at offset and returns its real size, or 0 when
// the walk has to stop.
size_t CheckStampedEntry(FormatStats& stats, const std::string& file, formats::ByteSpan data,
                         size_t offset, size_t stampEnd) {
    constexpr ParserId id = ParserId::ColFile;
    formats::ByteReader header({data.data + offset, data.size - offset});
    header.Skip(4);
    const size_t end = offset + kEntryPrefixBytes + header.U32();
    if (!header.Ok() || end > data.size + 1) {
        stats.Record(id, file, formats::ParseStatus{formats::ParseFailure::Truncated,
                                                    "peds.col entry at offset " +
                                                        std::to_string(offset) +
                                                        " overruns the file"});
        return 0;
    }
    if (offset < stampEnd) {
        stats.Tally(id, "peds.col entries", "overwritten by the stamp, not parsed");
        return end - offset;
    }
    const bool shortEntry = end != data.size && !ColFourCCAt(data, end) &&
                            (end - 1 == data.size || ColFourCCAt(data, end - 1));
    formats::ColModel model;
    formats::ParseStatus status;
    if (shortEntry) {
        status = formats::ParseHeaderlessColModel(
            {data.data + offset + kShortHeaderBytes, end - 1 - offset - kShortHeaderBytes}, model);
    } else {
        size_t entrySize = 0;
        status = formats::ParseColModel({data.data + offset, end - offset}, model, entrySize);
    }
    if (!stats.Record(id, file, status)) {
        return 0;
    }
    stats.AddItems(id, 1);
    stats.Tally(id, "peds.col entries",
                shortEntry ? "one byte short (21-byte name field), parsed" : "intact, parsed");
    CheckModel(stats, id, model);
    return end - offset - (shortEntry ? 1 : 0);
}

// Parses the entries after the stamp; the entries it overwrote are only counted.
void CheckStampedColFile(FormatStats& stats, const std::string& file, formats::ByteSpan data) {
    constexpr ParserId id = ParserId::ColFile;
    size_t stampEnd = 0;
    stats.Tally(id, "peds.col version stamp", ReadVersionStamp(data, stampEnd));
    size_t offset = 0;
    while (ColFourCCAt(data, offset)) {
        const size_t entrySize = CheckStampedEntry(stats, file, data, offset, stampEnd);
        if (entrySize == 0) {
            return;
        }
        offset += entrySize;
    }
    if (offset != data.size) {
        stats.Record(id, file, formats::ParseStatus{formats::ParseFailure::Leftover,
                                                    std::to_string(data.size - offset) +
                                                        " bytes after the last peds.col entry"});
    }
}

}

void CheckColFile(FormatStats& stats, const std::string& file, formats::ByteSpan data) {
    constexpr ParserId id = ParserId::ColFile;
    stats.CountInput(id, file);
    if (file == kVersionStampFile) {
        CheckStampedColFile(stats, file, data);
        return;
    }
    std::vector<formats::ColModel> models;
    if (!stats.Record(id, file, formats::ParseColFile(data, models))) {
        return;
    }
    stats.AddItems(id, models.size());
    stats.Range(id, "entries per file", static_cast<double>(models.size()));
    for (const formats::ColModel& model : models) {
        CheckModel(stats, id, model);
    }
}

void CheckDffCollision(FormatStats& stats, const std::string& file, formats::ByteSpan data) {
    constexpr ParserId id = ParserId::DffCollision;
    stats.CountInput(id, file);
    formats::ColModel model;
    const bool headerless = !formats::StartsWithColFourCC(data);
    size_t entrySize = data.size;
    formats::ParseStatus status = headerless ? formats::ParseHeaderlessColModel(data, model)
                                             : formats::ParseColModel(data, model, entrySize);
    if (status.Ok() && entrySize != data.size) {
        status = formats::ParseStatus{formats::ParseFailure::Leftover,
                                      std::to_string(data.size - entrySize) +
                                          " bytes after the collision entry"};
    }
    if (!stats.Record(id, file, status)) {
        return;
    }
    stats.AddItems(id, 1);
    stats.Tally(id, "entry form", headerless ? "COLL body without entry header" : "full entry");
    CheckModel(stats, id, model);
}
