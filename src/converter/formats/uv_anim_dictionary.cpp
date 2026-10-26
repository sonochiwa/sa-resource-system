#include "converter/formats/uv_anim_dictionary.h"

#include "converter/formats/rw_chunk.h"
#include "converter/rw_ids.h"

namespace formats {

namespace {

constexpr size_t kNameSize = 32;
// Key frame: time, six parameters, index of the previous key frame.
constexpr size_t kKeyFrameSize = 4 + 6 * 4 + 4;

ParseStatus ReadAnimation(ByteSpan data, UvAnimation& animation) {
    ByteReader reader(data);
    animation.version = reader.U32();
    animation.typeId = reader.U32();
    const uint32_t count = reader.U32();
    animation.flags = reader.U32();
    animation.duration = reader.F32();
    animation.unused = reader.U32();
    animation.name = reader.FixedString(kNameSize);
    for (float& channel : animation.nodeToUvChannel) {
        channel = reader.F32();
    }
    if (reader.HasItems(count, kKeyFrameSize)) {
        animation.frames.resize(count);
        for (UvAnimKeyFrame& frame : animation.frames) {
            frame.time = reader.F32();
            for (float& value : frame.uv) {
                value = reader.F32();
            }
            frame.previous = reader.I32();
        }
    }
    // The animation opens with one key frame per animated node at time 0; those
    // have no predecessor and their field holds no index.
    size_t start = 0;
    while (start < animation.frames.size() && animation.frames[start].time == 0.0f) {
        ++start;
    }
    for (size_t i = start; i < animation.frames.size() && reader.Ok(); ++i) {
        const int32_t previous = animation.frames[i].previous;
        if (start == 0 || previous != static_cast<int32_t>(i - start)) {
            reader.Fail(ParseFailure::Invalid, animation.name + ": key frame " +
                                                   std::to_string(i) + " follows frame " +
                                                   std::to_string(previous) +
                                                   "; unsupported UV node predecessor stride");
        }
    }
    return reader.Finish("the key frames");
}

}

ParseStatus ParseUvAnimDictionary(ByteSpan data, std::vector<UvAnimation>& animations) {
    std::vector<Chunk> children;
    ParseStatus status = ReadChunks(data, children);
    if (!status.Ok()) {
        return status;
    }
    if (children.empty() || children[0].type != kChunkStruct) {
        return InvalidStatus("the dictionary does not start with a Struct");
    }
    ByteReader counter(children[0].data);
    const uint32_t count = counter.U32();
    status = counter.Finish("the animation count");
    if (status.Ok() && children.size() - 1 != count) {
        return InvalidStatus(std::to_string(children.size() - 1) + " animations for a count of " +
                             std::to_string(count));
    }
    for (size_t i = 1; i < children.size() && status.Ok(); ++i) {
        if (children[i].type != kChunkAnimAnimation) {
            return InvalidStatus("unexpected " + ChunkLabel(children[i].type) +
                                 " in the dictionary");
        }
        animations.emplace_back();
        status = ReadAnimation(children[i].data, animations.back());
    }
    return status;
}

}
