#include "converter/ifp_validation.h"

#include "converter/ascii_text.h"
#include "converter/formats/ifp.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr ParserId kId = ParserId::Ifp;
constexpr float kUnitTolerance = 0.05f;

const char* ChannelName(const formats::IfpSequence& sequence) {
    if (sequence.hasScale) {
        return "rotation, translation, scale";
    }
    return sequence.hasTranslation ? "rotation, translation" : "rotation";
}

// Returns the time of the last key frame.
float CheckSequence(FormatStats& stats, const std::string& file, const std::string& format,
                    const formats::IfpSequence& sequence) {
    stats.Range(kId, "key frames per bone", static_cast<double>(sequence.frames.size()));
    stats.Tally(kId, "bone tag set", YesNo(sequence.boneTag != -1));
    if (sequence.frames.empty()) {
        stats.Tally(kId, "bones without key frames", format);
        return 0.0f;
    }
    stats.Tally(kId, "channels (" + format + ")", ChannelName(sequence));
    if (format == "ANP3") {
        stats.Tally(kId, "ANP3 frame type", std::to_string(sequence.frameType));
    }
    NumberRange norm;
    size_t offUnit = 0;
    bool ordered = true;
    float backward = 0.0f;
    bool unitScale = true;
    float previous = sequence.frames.front().time;
    for (const formats::IfpKeyFrame& frame : sequence.frames) {
        const formats::Quat& q = frame.rotation;
        const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        norm.Add(length);
        offUnit += std::fabs(length - 1.0f) > kUnitTolerance ? 1 : 0;
        ordered = ordered && frame.time >= previous;
        backward = std::max(backward, previous - frame.time);
        previous = frame.time;
        unitScale = unitScale && frame.scale.x == 1.0f && frame.scale.y == 1.0f &&
                    frame.scale.z == 1.0f;
    }
    stats.Range(kId, "rotation length (" + format + ")", norm);
    stats.Range(kId, "first key frame time (" + format + ")", sequence.frames.front().time);
    const std::string kind = format + ", " + ChannelName(sequence);
    stats.Tally(kId, "key frame times non-decreasing (" + kind + ")", YesNo(ordered));
    if (offUnit != 0) {
        stats.Tally(kId, "key frames with a rotation off unit length by over 0.05", format,
                    offUnit);
        stats.Tally(kId, "files with rotations off unit length by over 0.05", file);
    }
    if (!ordered) {
        stats.Range(kId, "largest backward time step (" + format + ")", backward);
        stats.Tally(kId, "files with decreasing key frame times", file);
    }
    if (sequence.hasScale) {
        stats.Tally(kId, "stored scale is 1", YesNo(unitScale));
    }
    return sequence.frames.back().time;
}

}

void CheckIfpFile(FormatStats& stats, const std::string& file, formats::ByteSpan data) {
    stats.CountInput(kId, file);
    formats::IfpFile ifp;
    const formats::ParseStatus status = formats::ParseIfp(data, ifp);
    stats.Tally(kId, "format", ifp.format);
    if (!stats.Record(kId, file, status)) {
        return;
    }
    stats.AddItems(kId, ifp.clips.size());
    stats.Range(kId, "clips per file (" + ifp.format + ")", static_cast<double>(ifp.clips.size()));
    for (const formats::IfpClip& clip : ifp.clips) {
        stats.Range(kId, "bones per clip (" + ifp.format + ")",
                    static_cast<double>(clip.sequences.size()));
        if (ifp.format == "ANP3") {
            stats.Tally(kId, "ANP3 clip flags", FormatHex(clip.flags, 1));
        }
        float duration = 0.0f;
        for (const formats::IfpSequence& sequence : clip.sequences) {
            duration = std::max(duration, CheckSequence(stats, file, ifp.format, sequence));
        }
        stats.Range(kId, "clip duration (" + ifp.format + ")", duration);
    }
}
