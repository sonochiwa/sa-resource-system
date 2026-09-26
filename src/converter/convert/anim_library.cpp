#include "converter/convert/anim_library.h"

#include "converter/ascii_text.h"
#include "converter/convert/anim_document.h"
#include "converter/convert/vehicle_converter.h"
#include "converter/file_io.h"
#include "converter/gltf/glb_writer.h"
#include "converter/json_writer.h"

#include <algorithm>
#include <set>
#include <system_error>

namespace convert {

namespace {

constexpr const char* kGenerator = "ResourceConverter";
// The engine keeps block names in 16 bytes and clip names in 24.
constexpr size_t kMaxBlockName = 15;
constexpr size_t kMaxClipName = 23;

std::string BuildManifest(AnimationOrigin origin) {
    JsonWriter json;
    json.BeginObject();
    json.UIntField("formatVersion", 1);
    json.StringField("type", "animationLibrary");
    if (origin == AnimationOrigin::Preloaded) {
        json.BoolField("preload", true);
    } else if (origin == AnimationOrigin::Cutscene) {
        json.BoolField("cutscene", true);
    }
    json.EndObject();
    return json.Text();
}

bool CheckNames(const AnimationSource& source, const formats::IfpFile& ifp,
                std::vector<std::string>& notes, std::string& error) {
    if (ToLowerAscii(ifp.blockName) != source.name) {
        notes.push_back("block name " + ifp.blockName + " differs from the file name");
    }
    if (source.origin != AnimationOrigin::Cutscene && source.name.size() > kMaxBlockName) {
        notes.push_back("block name longer than " + std::to_string(kMaxBlockName) +
                        " characters");
    }
    std::set<std::string> names;
    for (const formats::IfpClip& clip : ifp.clips) {
        if (!names.insert(ToLowerAscii(clip.name)).second) {
            error = "two clips are named " + clip.name;
            return false;
        }
        if (clip.name.size() > kMaxClipName) {
            notes.push_back("clip name " + clip.name + " is longer than " +
                            std::to_string(kMaxClipName) + " characters");
        }
    }
    return true;
}

// The engine's clip length is the latest stored key time; the converted clip
// ends at its latest key after every sequence starts at zero.
bool DurationChanges(const formats::IfpClip& clip) {
    float stored = 0.0f;
    float converted = 0.0f;
    for (const formats::IfpSequence& sequence : clip.sequences) {
        if (!sequence.frames.empty()) {
            stored = std::max(stored, sequence.frames.back().time);
            converted = std::max(converted, sequence.frames.back().time -
                                                sequence.frames.front().time);
        }
    }
    return stored != converted;
}

void NoteAdjustments(const KeyAdjustments& adjustments, size_t durationChanges,
                     std::vector<std::string>& notes) {
    const auto note = [&notes](size_t count, const std::string& text) {
        if (count > 0) {
            notes.push_back(std::to_string(count) + " " + text);
        }
    };
    note(adjustments.invalidKeys, "keys with NaN, infinite or zero values dropped");
    note(adjustments.normalisedRotations,
         "rotations normalised from a length off unit by over 0.05");
    note(adjustments.shiftedSequences,
         "sequences whose first key is not at time 0 now start at 0, as the engine plays them");
    note(adjustments.raisedTimes,
         "keys at or before the previous key's time moved 1 ms after it");
    note(durationChanges, "clips end at a time other than the engine's clip length");
}

bool MakeDirectories(const std::filesystem::path& directory, std::string& error) {
    std::error_code code;
    std::filesystem::create_directories(directory, code);
    if (code) {
        error = "cannot create " + PathToUtf8(directory) + ": " + code.message();
        return false;
    }
    return true;
}

}

std::filesystem::path AnimationLibraryDirectory(const std::filesystem::path& outDir,
                                                const std::string& name) {
    return outDir / std::filesystem::u8path(kBaseContentDir) /
           std::filesystem::u8path(kAnimationsDir) / std::filesystem::u8path(name);
}

bool ConvertAnimationLibrary(AnimationFiles& files, const PedSkeleton& skeleton,
                             const AnimationSource& source, const std::filesystem::path& outDir,
                             AnimationConversion& result, std::string& error) {
    std::vector<uint8_t> bytes;
    if (!files.Read(source, bytes, error)) {
        return false;
    }
    formats::IfpFile ifp;
    const formats::ParseStatus status = formats::ParseIfp({bytes.data(), bytes.size()}, ifp);
    if (!status.Ok()) {
        error = source.location + ": " + status.message;
        return false;
    }
    if (!CheckNames(source, ifp, result.notes, error)) {
        return false;
    }
    const bool anpk = ifp.format == "ANPK";
    gltf::Document document;
    document.generator = kGenerator;
    AnimationDocumentBuilder builder(skeleton, source.name, document);
    size_t durationChanges = 0;
    for (const formats::IfpClip& clip : ifp.clips) {
        const size_t channels = builder.AddClip(clip, anpk, result.adjustments, result.notes);
        result.channels += channels;
        result.clips += channels > 0 ? 1 : 0;
        durationChanges += DurationChanges(clip) ? 1 : 0;
    }
    builder.Finish();
    NoteAdjustments(result.adjustments, durationChanges, result.notes);
    if (builder.ExtraBoneNodes() > 0) {
        result.notes.push_back(std::to_string(builder.ExtraBoneNodes()) +
                               " bone IDs outside the stock skeleton got their own nodes");
    }
    if (builder.NamedNodes() > 0) {
        result.notes.push_back(std::to_string(builder.NamedNodes()) +
                               " nodes bind sequences without a bone ID by name");
    }
    const std::filesystem::path directory = AnimationLibraryDirectory(outDir, source.name);
    result.glb = directory / std::filesystem::u8path(source.name + ".glb");
    result.manifest = directory / "asset.json";
    return MakeDirectories(directory, error) && gltf::WriteGlb(document, result.glb, error) &&
           WriteFileText(result.manifest, BuildManifest(source.origin), error);
}

}
