#pragma once

#include "converter/img_archive.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace convert {

enum class AnimationOrigin {
    // anim/ped.ifp, loaded at startup and never streamed out.
    Preloaded,
    // An IFP in models/gta3.img or models/gta_int.img, streamed as an anim block.
    Streamed,
    // An IFP in anim/cuts.img, loaded by the cutscene manager.
    Cutscene,
};

struct AnimationSource {
    // Lower-case file stem: the asset name and, for blocks, the block name.
    std::string name;
    // Where the file was read, for messages: "anim/ped.ifp", "models/gta3.img/bar.ifp".
    std::string location;
    AnimationOrigin origin = AnimationOrigin::Streamed;
    // Index into the opened archives, or -1 for the loose ped.ifp.
    int archive = -1;
    size_t entry = 0;
};

// Every IFP file the game loads. anim/anim.img is not read: it holds copies
// of the gta3.img animation blocks, and the game streams those from gta3.img.
class AnimationFiles {
public:
    bool Open(const std::filesystem::path& gameDir, std::string& error);

    const std::vector<AnimationSource>& Sources() const { return sources; }
    // name is compared case-insensitively; nullptr when the game has no such IFP.
    const AnimationSource* Find(const std::string& name) const;
    bool Read(const AnimationSource& source, std::vector<uint8_t>& bytes, std::string& error);

private:
    bool AddArchive(const char* relative, AnimationOrigin origin, std::string& error);
    bool Add(AnimationSource source, std::string& error);

    std::filesystem::path root;
    std::vector<std::unique_ptr<ImgArchive>> archives;
    std::vector<AnimationSource> sources;
    std::map<std::string, size_t> byName;
};

}
