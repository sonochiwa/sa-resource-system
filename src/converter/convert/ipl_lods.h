#pragma once

#include "converter/convert/object_archives.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>

namespace convert {

// LOD links of the map placements, read without changing anything: the inst
// sections of the text IPLs listed in gta.dat, whose lod column indexes the
// same file's instances, and the binary stream IPLs of the IMG archives
// (<name>_stream<N>.ipl), whose lod column indexes the instances of the text
// IPL <name>.
class IplLods {
public:
    struct Links {
        // LOD model IDs the instances of a model link to.
        std::set<int32_t> lods;
        size_t instances = 0;
        size_t withoutLod = 0;
    };

    bool Load(const std::filesystem::path& gameDir, ArchiveSet& archives, std::string& error);

    // The LOD model every placement of this model links to, or -1 when
    // placements disagree, some have none, or the model is never placed.
    int32_t UniqueLod(int32_t modelId) const;
    const Links* For(int32_t modelId) const;
    size_t TextInstances() const { return textInstances; }
    size_t StreamInstances() const { return streamInstances; }
    size_t BrokenLinks() const { return brokenLinks; }

private:
    struct Instance {
        int32_t model = -1;
        int32_t lod = -1;
    };

    void AddLinks(const std::vector<Instance>& instances, const std::vector<Instance>& targets);

    std::map<std::string, std::vector<Instance>> textIpls;
    std::map<int32_t, Links> links;
    size_t textInstances = 0;
    size_t streamInstances = 0;
    size_t brokenLinks = 0;
};

}
