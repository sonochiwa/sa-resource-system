#pragma once

#include "converter/convert/game_files.h"

#include <cstdint>
#include <string>
#include <vector>

namespace convert {

// A peds line of data\peds.ide, read as CFileLoader::LoadPedObject reads it.
struct PedDefinition {
    int id = 0;
    std::string model;
    std::string txd;
    std::string pedType;
    std::string statType;
    std::string animGroup;
    uint32_t carsMask = 0;
    uint32_t flags = 0;
    std::string animFile;
    int radio1 = 0;
    int radio2 = 0;
    std::string voiceType;
    std::string voiceMin;
    std::string voiceMax;
};

// Every peds line, in file order.
bool LoadPedDefinitions(const GameFiles& files, std::vector<PedDefinition>& peds,
                        std::string& error);

}
