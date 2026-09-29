#include "converter/formats/ifp.h"

#include "converter/ascii_text.h"

#include <cstring>

namespace formats {

namespace {

constexpr size_t kAnp3NameSize = 24;
constexpr size_t kAnpkObjectNameSize = 28;
constexpr size_t kSectionHeaderSize = 8;
constexpr float kCompressedRotationScale = 1.0f / 4096.0f;
constexpr float kCompressedTimeScale = 1.0f / 60.0f;
constexpr float kCompressedTranslationScale = 1.0f / 1024.0f;

// ANP3 frame types: rotation, rotation and translation, then both compressed.
constexpr uint32_t kFrameRotation = 1;
constexpr uint32_t kFrameRotationTranslation = 2;
constexpr uint32_t kFrameCompressed = 3;
constexpr uint32_t kFrameCompressedTranslation = 4;
// ANP3 clip flag set when the clip's sequences use the compressed frame types.
constexpr uint32_t kClipCompressed = 1;

size_t Anp3FrameSize(uint32_t frameType) {
    switch (frameType) {
    case kFrameRotation:
        return 20;
    case kFrameRotationTranslation:
        return 32;
    case kFrameCompressed:
        return 10;
    case kFrameCompressedTranslation:
        return 16;
    default:
        return 0;
    }
}

Quat ReadQuat(ByteReader& reader) {
    Quat rotation;
    rotation.x = reader.F32();
    rotation.y = reader.F32();
    rotation.z = reader.F32();
    rotation.w = reader.F32();
    return rotation;
}

void ReadCompressedFrame(ByteReader& reader, bool translation, IfpKeyFrame& frame) {
    frame.rotation.x = reader.I16() * kCompressedRotationScale;
    frame.rotation.y = reader.I16() * kCompressedRotationScale;
    frame.rotation.z = reader.I16() * kCompressedRotationScale;
    frame.rotation.w = reader.I16() * kCompressedRotationScale;
    frame.time = reader.I16() * kCompressedTimeScale;
    if (translation) {
        frame.translation.x = reader.I16() * kCompressedTranslationScale;
        frame.translation.y = reader.I16() * kCompressedTranslationScale;
        frame.translation.z = reader.I16() * kCompressedTranslationScale;
    }
}

ParseStatus ReadAnp3Sequence(ByteReader& reader, IfpSequence& sequence, uint64_t& frameBytes) {
    sequence.name = reader.FixedString(kAnp3NameSize);
    sequence.frameType = reader.U32();
    const uint32_t count = reader.U32();
    sequence.boneTag = reader.I32();
    const size_t frameSize = Anp3FrameSize(sequence.frameType);
    if (reader.Ok() && frameSize == 0) {
        return InvalidStatus(sequence.name + ": frame type " + std::to_string(sequence.frameType));
    }
    sequence.compressed = sequence.frameType >= kFrameCompressed;
    sequence.hasTranslation =
        sequence.frameType == kFrameRotationTranslation ||
        sequence.frameType == kFrameCompressedTranslation;
    if (reader.HasItems(count, frameSize)) {
        sequence.frames.resize(count);
        for (IfpKeyFrame& frame : sequence.frames) {
            if (sequence.compressed) {
                ReadCompressedFrame(reader, sequence.hasTranslation, frame);
                continue;
            }
            frame.rotation = ReadQuat(reader);
            frame.time = reader.F32();
            if (sequence.hasTranslation) {
                frame.translation = reader.ReadVec3();
            }
        }
    }
    frameBytes += static_cast<uint64_t>(count) * frameSize;
    return reader.Status();
}

ParseStatus ReadAnp3Clip(ByteReader& reader, IfpClip& clip) {
    // Sequence header: name, frame type, frame count, bone tag.
    constexpr size_t kSequenceHeaderSize = kAnp3NameSize + 12;
    clip.name = reader.FixedString(kAnp3NameSize);
    const uint32_t count = reader.U32();
    clip.frameDataSize = reader.U32();
    clip.flags = reader.U32();
    if (!reader.HasItems(count, kSequenceHeaderSize)) {
        return reader.Status();
    }
    clip.sequences.resize(count);
    uint64_t frameBytes = 0;
    for (IfpSequence& sequence : clip.sequences) {
        const ParseStatus status = ReadAnp3Sequence(reader, sequence, frameBytes);
        if (!status.Ok()) {
            return ParseStatus{status.failure, clip.name + ": " + status.message};
        }
        if (sequence.compressed != ((clip.flags & kClipCompressed) != 0)) {
            return InvalidStatus(clip.name + ": frame type " +
                                 std::to_string(sequence.frameType) + " in a clip with flags " +
                                 std::to_string(clip.flags));
        }
    }
    if (frameBytes != clip.frameDataSize) {
        return InvalidStatus(clip.name + ": frames take " + std::to_string(frameBytes) +
                             " bytes, the clip declares " + std::to_string(clip.frameDataSize));
    }
    return reader.Status();
}

ParseStatus ParseAnp3(ByteReader& reader, IfpFile& ifp) {
    ifp.blockName = reader.FixedString(kAnp3NameSize);
    const uint32_t count = reader.U32();
    if (!reader.HasItems(count, kAnp3NameSize + 12)) {
        return reader.Status();
    }
    ifp.clips.resize(count);
    for (size_t i = 0; i < ifp.clips.size(); ++i) {
        const ParseStatus status = ReadAnp3Clip(reader, ifp.clips[i]);
        if (!status.Ok()) {
            return ParseStatus{status.failure, "clip " + std::to_string(i) + " " + status.message};
        }
    }
    return reader.Finish("the last clip");
}

// Reads an ANPK section header and its payload. Leaf sections are padded to
// four bytes after the payload; the declared size excludes the padding.
bool ReadSection(ByteReader& reader, const char* expected, ByteSpan& payload, bool padded) {
    const ByteSpan id = reader.Take(4);
    const uint32_t size = reader.U32();
    if (!reader.Ok()) {
        return false;
    }
    if (std::memcmp(id.data, expected, 4) != 0) {
        reader.Fail(ParseFailure::Invalid,
                    "expected section " + std::string(expected) + ", found " +
                        std::string(reinterpret_cast<const char*>(id.data), 4) + " at offset " +
                        std::to_string(reader.Offset() - kSectionHeaderSize));
        return false;
    }
    payload = reader.Take(size);
    if (padded && size % 4 != 0) {
        reader.Skip(4 - size % 4);
    }
    return reader.Ok();
}

ParseStatus Nested(const ByteReader& inner, ByteReader& outer, const char* what) {
    ByteReader copy = inner;
    const ParseStatus status = copy.Finish(what);
    if (!status.Ok()) {
        outer.Fail(status.failure, status.message);
    }
    return outer.Status();
}

void ReadAnpkFrames(ByteReader& reader, uint32_t count, IfpSequence& sequence) {
    ByteSpan payload;
    if (reader.Remaining() < kSectionHeaderSize) {
        reader.Fail(ParseFailure::Truncated, sequence.name + ": key frame section missing");
        return;
    }
    const char* kinds[] = {"KR00", "KRT0", "KRTS"};
    ByteReader probe = reader;
    const std::string kind = probe.FixedString(4);
    size_t match = 0;
    while (match < 3 && kind != kinds[match]) {
        ++match;
    }
    if (match == 3 || !ReadSection(reader, kinds[match], payload, false)) {
        reader.Fail(ParseFailure::Invalid, sequence.name + ": key frame section " + kind);
        return;
    }
    sequence.hasTranslation = match >= 1;
    sequence.hasScale = match == 2;
    ByteReader frames(payload);
    sequence.frames.resize(frames.HasItems(count, 20) ? count : 0);
    for (IfpKeyFrame& frame : sequence.frames) {
        frame.rotation = ReadQuat(frames);
        frame.translation = sequence.hasTranslation ? frames.ReadVec3() : Vec3{};
        frame.scale = sequence.hasScale ? frames.ReadVec3() : Vec3{1.0f, 1.0f, 1.0f};
        frame.time = frames.F32();
    }
    Nested(frames, reader, "the key frames");
}

void ReadAnpkSequence(ByteReader& reader, IfpSequence& sequence) {
    ByteSpan objectSpan;
    if (!ReadSection(reader, "ANIM", objectSpan, true)) {
        return;
    }
    // Object: name, frame count, first and last frame, then an optional bone tag
    // and an optional field no reader uses.
    ByteReader object(objectSpan);
    sequence.name = object.FixedString(kAnpkObjectNameSize);
    const uint32_t count = object.U32();
    object.Skip(8);
    if (object.Remaining() >= 4) {
        sequence.boneTag = object.I32();
    }
    if (object.Remaining() >= 4) {
        object.Skip(4);
    }
    Nested(object, reader, "the ANIM section");
    if (reader.Ok() && count != 0) {
        ReadAnpkFrames(reader, count, sequence);
    }
}

void ReadAnpkClip(ByteReader& reader, IfpClip& clip) {
    ByteSpan name;
    ByteSpan data;
    ByteSpan info;
    if (!ReadSection(reader, "NAME", name, true) || !ReadSection(reader, "DGAN", data, false)) {
        return;
    }
    clip.name = ByteReader(name).FixedString(name.size);
    ByteReader dgan(data);
    if (!ReadSection(dgan, "INFO", info, true)) {
        Nested(dgan, reader, "the DGAN section");
        return;
    }
    ByteReader infoReader(info);
    const uint32_t count = infoReader.U32();
    infoReader.Skip(4);
    Nested(infoReader, dgan, "the DGAN INFO section");
    if (dgan.HasItems(count, 2 * kSectionHeaderSize)) {
        clip.sequences.resize(count);
    }
    for (IfpSequence& sequence : clip.sequences) {
        ByteSpan channel;
        if (!ReadSection(dgan, "CPAN", channel, false)) {
            break;
        }
        ByteReader cpan(channel);
        ReadAnpkSequence(cpan, sequence);
        Nested(cpan, dgan, "the CPAN section");
    }
    Nested(dgan, reader, "the DGAN section");
}

ParseStatus ParseAnpk(ByteReader& reader, IfpFile& ifp) {
    ByteSpan info;
    if (!ReadSection(reader, "INFO", info, true)) {
        return reader.Status();
    }
    ByteReader infoReader(info);
    const uint32_t count = infoReader.U32();
    ifp.blockName = infoReader.FixedString(infoReader.Remaining());
    if (!Nested(infoReader, reader, "the package INFO section").Ok() ||
        !reader.HasItems(count, 4 * kSectionHeaderSize)) {
        return reader.Status();
    }
    ifp.clips.resize(count);
    for (size_t i = 0; i < ifp.clips.size(); ++i) {
        ReadAnpkClip(reader, ifp.clips[i]);
        if (!reader.Ok()) {
            return ParseStatus{reader.Status().failure, "clip " + std::to_string(i) + " " +
                                                            ifp.clips[i].name + ": " +
                                                            reader.Status().message};
        }
    }
    return reader.Finish("the last clip");
}

}

ParseStatus ParseIfp(ByteSpan file, IfpFile& ifp) {
    ByteReader reader(file);
    ifp.format = reader.FixedString(4);
    const uint32_t size = reader.U32();
    if (!reader.Ok()) {
        return reader.Status();
    }
    if (size > reader.Remaining()) {
        return ParseStatus{ParseFailure::Truncated, "package of " + std::to_string(size) +
                                                        " bytes, " +
                                                        std::to_string(reader.Remaining()) +
                                                        " left"};
    }
    ByteReader package(reader.Take(size));
    ParseStatus status;
    if (ifp.format == "ANP3") {
        status = ParseAnp3(package, ifp);
    } else if (ifp.format == "ANPK") {
        status = ParseAnpk(package, ifp);
    } else {
        return InvalidStatus("unknown IFP format " + ifp.format);
    }
    for (size_t i = reader.Offset(); i < file.size && status.Ok(); ++i) {
        if (file.data[i] != 0) {
            status = ParseStatus{ParseFailure::Leftover,
                                 std::to_string(file.size - reader.Offset()) +
                                     " bytes after the package are not zero padding"};
        }
    }
    return status;
}

Quat EngineRotation(const Quat& stored, bool anpk) {
    if (!anpk) {
        return stored;
    }
    Quat result = stored;
    result.x = -stored.x;
    result.y = -stored.y;
    result.z = -stored.z;
    return result;
}

bool IsSuperseded(const IfpClip& clip, size_t index) {
    const IfpSequence& sequence = clip.sequences[index];
    for (size_t i = index + 1; i < clip.sequences.size(); ++i) {
        const IfpSequence& later = clip.sequences[i];
        const bool same = sequence.boneTag != -1 || later.boneTag != -1
                              ? sequence.boneTag == later.boneTag
                              : ToLowerAscii(sequence.name) == ToLowerAscii(later.name);
        if (same) {
            return true;
        }
    }
    return false;
}

}
