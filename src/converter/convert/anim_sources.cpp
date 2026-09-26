#include "converter/convert/anim_sources.h"

#include "converter/ascii_text.h"
#include "converter/file_io.h"

namespace convert {

namespace {

constexpr const char* kPedAnimations = "anim/ped.ifp";

struct ArchiveSpec {
    const char* path;
    AnimationOrigin origin;
};

// The IMG archives the game streams animations from, in the game's search order.
constexpr ArchiveSpec kArchives[] = {
    {"models/gta3.img", AnimationOrigin::Streamed},
    {"models/gta_int.img", AnimationOrigin::Streamed},
    {"anim/cuts.img", AnimationOrigin::Cutscene},
};

}

bool AnimationFiles::Open(const std::filesystem::path& gameDir, std::string& error) {
    root = gameDir;
    AnimationSource ped;
    ped.name = "ped";
    ped.location = kPedAnimations;
    ped.origin = AnimationOrigin::Preloaded;
    if (!std::filesystem::exists(root / std::filesystem::u8path(kPedAnimations))) {
        error = std::string(kPedAnimations) + " is missing";
        return false;
    }
    if (!Add(ped, error)) {
        return false;
    }
    for (const ArchiveSpec& spec : kArchives) {
        if (!AddArchive(spec.path, spec.origin, error)) {
            return false;
        }
    }
    return true;
}

bool AnimationFiles::AddArchive(const char* relative, AnimationOrigin origin,
                                std::string& error) {
    auto archive = std::make_unique<ImgArchive>();
    if (!archive->Open(root / std::filesystem::u8path(relative), error)) {
        return false;
    }
    const int index = static_cast<int>(archives.size());
    const std::vector<ImgEntry>& entries = archive->Entries();
    archives.push_back(std::move(archive));
    for (size_t i = 0; i < entries.size(); ++i) {
        std::string stem;
        std::string extension;
        SplitFileName(entries[i].name, stem, extension);
        if (extension != "ifp") {
            continue;
        }
        AnimationSource source;
        source.name = stem;
        source.location = std::string(relative) + "/" + ToLowerAscii(entries[i].name);
        source.origin = origin;
        source.archive = index;
        source.entry = i;
        if (!Add(source, error)) {
            return false;
        }
    }
    return true;
}

bool AnimationFiles::Add(AnimationSource source, std::string& error) {
    const auto found = byName.find(source.name);
    if (found != byName.end()) {
        // Assets are named by file stem, so two IFPs with one stem cannot both be converted.
        error = source.location + " has the same name as " + sources[found->second].location;
        return false;
    }
    byName.emplace(source.name, sources.size());
    sources.push_back(std::move(source));
    return true;
}

const AnimationSource* AnimationFiles::Find(const std::string& name) const {
    const auto found = byName.find(ToLowerAscii(name));
    return found == byName.end() ? nullptr : &sources[found->second];
}

bool AnimationFiles::Read(const AnimationSource& source, std::vector<uint8_t>& bytes,
                          std::string& error) {
    if (source.archive < 0) {
        return ReadFileBytes(root / std::filesystem::u8path(source.location), bytes, error);
    }
    ImgArchive& archive = *archives[static_cast<size_t>(source.archive)];
    return archive.ReadEntry(archive.Entries()[source.entry], bytes, error);
}

}
