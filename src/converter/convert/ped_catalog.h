#pragma once

#include "converter/convert/game_files.h"
#include "converter/convert/ped_definition.h"

#include <filesystem>
#include <string>
#include <vector>

namespace convert {

struct PedSource {
    // Lower case, as the asset directory is named.
    std::string model;
    std::string txd;
    // A special character: no IDE line, loaded by name into a special slot.
    bool loadedByName = false;
    PedDefinition definition;
};

// The peds the converter writes (format.md 8.1, 9.3): every peds.ide line whose
// DFF is in models\gta3.img, in file order, then every DFF there that no IDE
// names and that holds a skinned clump with the stock ped hierarchy (the
// special characters scripts load by name). IDE lines without a DFF (the
// player and the special slots) and skinned DFFs without the stock hierarchy
// are listed in skipped with the reason.
bool ListPedSources(GameFiles& files, const std::filesystem::path& gameDir,
                    std::vector<PedSource>& peds, std::vector<std::string>& skipped,
                    std::string& error);

// Node count of the HAnim hierarchy of an IMG DFF with one skinned clump; 0
// for any other DFF.
size_t SkinnedHierarchyNodes(GameFiles& files, const std::string& entry);

}
